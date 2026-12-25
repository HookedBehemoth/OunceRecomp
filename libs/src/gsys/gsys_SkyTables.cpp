#include "gsys/gsys_SkyTables.h"
#include "nn/util/util_MinMax.h"

#include <cmath>
#include <cstring>

#include "agl/agl_GPUMemBlock.h"
#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_TextureDraw.h"
#include "agl/agl_UniformRing.h"
#include "engine/engine_Calls.h"
#include "engine/engine_Deviation.h"
#include "gsys/gsys_PostStage.h"
#include "gsys/gsys_SkyAtmosphere.h"
#include "ounce/ounce_Texels.h"
#include "nn/gfx/gfx_CommandBuffer.h"

namespace gsys {

namespace {

constexpr u32 kTexture_Transmittance = 4;
constexpr u32 kTexture_Unk428 = 5;
constexpr u32 kTexture_Unk238 = 6;
constexpr u32 kColorMaskAll = 0xf;
constexpr u32 kColorMaskRgb = 7;

constexpr u32 kAllTargets = 0xff;
constexpr u32 kTarget_Clear = 1u << 0;   // the buffer's targets unset first
constexpr u32 kTarget_Size = 1u << 1;    // the buffer and its viewport sized to the texture
constexpr u32 kTarget_New = kTarget_Clear | kTarget_Size;

/// The texture's layer as the view buffer's colour target `slot` (f_802a41f0)
void ShowTarget(agl::DrawHolder& holder, EnvSkyFogSettings& view, const agl::TextureData& texture, u32 layer, u32 slot, u32 flags) {
    agl::RenderBuffer& buffer = view.GetBuffer();
    if ((flags & kTarget_Clear) != 0) {
        for (s32 i = 0; i < agl::RenderBuffer::ColorTargetCount; ++i) buffer.SetRenderTargetColor(i, nullptr);
        buffer.SetRenderTargetDepth(nullptr);
    }
    if (flags >= kTarget_Size) {   // (the game compares the flags, it does not test the bit)
        const auto width = static_cast<f32>(texture.shape.GetShownWidth());
        const auto height = static_cast<f32>(texture.shape.GetShownHeight());
        buffer.SetVirtualSize(width, height);
        buffer.SetPhysicalArea(0.0f, 0.0f, width, height);
        const agl::Viewport viewport = agl::record::MakeViewport(width, height);
        agl::record::SetViewport(viewport, holder, buffer);
    }
    agl::TargetData& target = view.GetTarget(slot);
    target.Show(texture, 0, layer);
    buffer.SetRenderTargetColor(slot, &target);
    view.usedTargets |= static_cast<u8>(1u << slot);
}

/// Draws into one of the view's textures (f_802a41f0 and what follows it)
class TableTarget {
public:
    TableTarget(agl::DrawHolder& holder, EnvSkyFogSettings& view, const agl::TextureData& texture)
        : m_Holder(holder), m_View(view) {
        ShowTarget(holder, view, texture, 0, 0, kTarget_New);
        agl::record::BeginTargets(view.GetBuffer(), holder, kAllTargets);
    }
    ~TableTarget() {
        constexpr u32 kTargetsThenTextures = nn::gfx::BarrierBit_OrderFragments | nn::gfx::BarrierBit_InvalidateTexture;
        agl::record::PopTarget(m_Holder);
        const bool takesL2 = (agl::GetRenderManager().barrierFlags & agl::RenderManager::BarrierFlag_L2Cache) != 0;
        nn::gfx::CommandBuffer(m_Holder.pCommands).Barrier(takesL2 ? kTargetsThenTextures | nn::gfx::BarrierBit_InvalidateL2Cache
                                                                         : kTargetsThenTextures);
        m_View.usedTargets = 0;
    }
    TableTarget(const TableTarget&) = delete;
    TableTarget& operator=(const TableTarget&) = delete;

private:
    agl::DrawHolder& m_Holder;
    EnvSkyFogSettings& m_View;
};

void ApplyState(agl::DrawHolder& holder, u32 colorMask) {
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags &= ~1u;
    if (colorMask != kColorMaskAll) state.colorMask = (state.colorMask & ~kColorMaskAll) | colorMask;
    agl::record::Apply(state, holder);
}

void BindBlocks(agl::DrawHolder& holder, const agl::ShaderProgram& program, RmSkyGround& sky, EnvSkyFogSettings& view) {
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(sky.GetDimsBlock(), holder, program.GetUniformBlockLocation(0), 0);
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(view.GetAtmosphereBlock(), holder, program.GetUniformBlockLocation(1), 0);
}

agl::TextureSampler& AsSampler(agl::TextureSamplerData& sampler) { return sampler; }

const agl::ShaderProgram& GetSkyProgram(const RmSkyGround& sky) {
    constexpr u32 kOption_Stars = 2;   // (both names are guesses)
    constexpr u32 kOption_Second = 1;
    const agl::ShaderProgramVariations& variations = *sky.GetProgram(RmSkyGround::Program_Table).pVariations;
    u32 index = 0;
    if (NN_UTIL_HAS_ANY(sky.flags, RmSkyGroundFlag::TableOption1)) index += variations.GetOptionStride(kOption_Second);
    if (NN_UTIL_HAS_ANY(sky.flags, RmSkyGroundFlag::TableOption2)) index += variations.GetOptionStride(kOption_Stars);
    return *variations.GetVariation(index);
}

/// The colour of Flag_FillTables, alpha 1
struct FillColor {
    f32 color[4];
    FillColor() {
        const auto* pColor = engine::pSkyTableFill;
        color[0] = pColor[0];
        color[1] = pColor[1];
        color[2] = pColor[2];
        color[3] = 1.0f;
    }
};

/// The same colour on the texture's whole area
void FillTable(agl::DrawHolder& holder, EnvSkyFogSettings& view, agl::TextureSamplerData& table) {
    const TableTarget target(holder, view, table);
    const FillColor fill;
    agl::record::FillColor(holder, table.shape, fill.color);
}

}  // namespace

void DrawSkyTables(RmSkyGround& sky, agl::DrawHolder& holder, u32 viewSlot) {
    constexpr RmSkyGroundFlag kOn = static_cast<RmSkyGroundFlag>(7);
    constexpr RmSkyGroundFlag kAnyUse = RmSkyGroundFlag::Unk5 | RmSkyGroundFlag::Fog;
    if (!NN_UTIL_HAS_ALL(sky.flags, kOn)) return;
    EnvSkyFogSettings& view = sky.pFogSettings[viewSlot < sky.viewCount ? viewSlot : 0];
    if (view.enabledA != 1 || NN_UTIL_HAS_ANY(sky.flags, RmSkyGroundFlag::TablesKept) ||
        !NN_UTIL_HAS_ANY(sky.flags, kAnyUse)) return;

    ApplyState(holder, kColorMaskAll);
    {
        const TableTarget target(holder, view, view.table);
        const agl::ShaderProgram& program = GetSkyProgram(sky);
        agl::record::BindProgram(program, holder);
        BindBlocks(holder, program, sky, view);
        agl::record::BindTexture(program, holder, kTexture_Transmittance, AsSampler(sky.GetTexture330()));
        DrawScreenQuad(holder);
    }
    if (NN_UTIL_HAS_ANY(sky.flags, RmSkyGroundFlag::MoreTables)) {
        {
            const TableTarget target(holder, view, view.GetTableB());
            const agl::ShaderProgram& program = *sky.GetProgram(RmSkyGround::Program_TableB).pVariations->pDefault;
            agl::record::BindProgram(program, holder);
            BindBlocks(holder, program, sky, view);
            agl::record::BindTexture(program, holder, kTexture_Unk428, AsSampler(sky.GetTexture428()));
            agl::record::BindTexture(program, holder, kTexture_Unk238, AsSampler(sky.GetTexture238()));
            DrawScreenQuad(holder);
        }
        const TableTarget target(holder, view, view.GetTableC());
        const agl::ShaderProgram& program = *sky.GetProgram(RmSkyGround::Program_TableC).pVariations->pDefault;
        agl::record::BindProgram(program, holder);
        BindBlocks(holder, program, sky, view);
        agl::record::BindTexture(program, holder, kTexture_Unk238, AsSampler(sky.GetTexture238()));
        DrawScreenQuad(holder);
    }
    if (!NN_UTIL_HAS_ANY(sky.flags, RmSkyGroundFlag::FillTables)) return;
    ApplyState(holder, kColorMaskRgb);
    FillTable(holder, view, view.table);
    if (!NN_UTIL_HAS_ANY(sky.flags, RmSkyGroundFlag::MoreTables)) return;
    FillTable(holder, view, view.GetTableB());
    FillTable(holder, view, view.GetTableC());
}

namespace {

/// Where a layer of the bake's 3D textures is in the atmosphere (Bruneton's r and rho for the layer's fraction)
struct BakeLayer {
    f32 toTop = 0.0f;        // the atmosphere's radius less r
    f32 rhoPlusTop = 0.0f;   // rho plus the top's (the horizon's distance from the top)
    f32 height = 0.0f;       // r less the planet's radius
    f32 rho = 0.0f;          // the horizon's distance from r
};
static_assert(sizeof(BakeLayer) == 0x10);

/// What the bake's passes read (a ring copy for each draw)
struct BakeConstants {
    nn::util::Float3 rayleigh{};   // +0x00
    f32 mie = 0.0f;                // +0x0c
    f32 symmetricalPropertyMie = 0.0f;   // +0x10: the sky's bakeSymmetricalPropertyMie
    f32 heightRayleigh = 0.0f;     // +0x14
    f32 heightMie = 0.0f;          // +0x18
    u32 unk1c = 0;                 // (the game's is the stack's)
    BakeLayer layer;               // +0x20
};
static_assert(sizeof(BakeConstants) == 0x30);

/// What the passes that add to the sky's own textures read
struct BakeAddConstants {
    nn::util::Float3 rayleigh{};                    // +0x00
    f32 mie = 0.0f;                                 // +0x0c
    f32 symmetricalPropertyMie = 0.0f;              // +0x10: the sky's bakeSymmetricalPropertyMie
    f32 amplifiers[2] = {1.0f, 1.0f};               // +0x14: cAmplifierReyleigh, cAmplifierMie
    u32 unk1c = 0;                                  // (the stack's)
    nn::util::Float3 up = {0.0f, 1.0f, 0.0f};       // +0x20
    u32 unk2c = 0;                                  // (the stack's)
    nn::util::Float3 ones = {1.0f, 1.0f, 1.0f};     // +0x30
    f32 layerFraction = 0.0f;                       // +0x3c
    BakeLayer layer;                                // +0x40
    u8 unk50[0x24] = {};
    s32 effectiveBelowHorizon = 1;                  // +0x74
    u8 unk78[0x78] = {};                            // (the stack's)
};
static_assert(NN_OFFSETOF(BakeAddConstants, layer) == 0x40);
static_assert(NN_OFFSETOF(BakeAddConstants, effectiveBelowHorizon) == 0x74);
static_assert(sizeof(BakeAddConstants) == 0xf0);

BakeLayer CalcLayer(const RmSkyGround& sky, u32 layer, f32& fraction) {
    constexpr f32 kEdge = 0.001f;   // keeps the first and the last layer inside the atmosphere
    const f32 top = sky.atmosphereRadius;
    const f32 ground = sky.planetRadius;
    const f32 topRho2 = -(ground * ground) + top * top;
    fraction = static_cast<f32>(layer) / static_cast<f32>(sky.altitudeSamples - 1);
    f32 edge = fraction < 1.0f ? 0.0f : -kEdge;
    if (fraction <= 0.0f) edge = kEdge;
    const f32 r = std::sqrt(topRho2 * fraction * fraction + ground * ground) + edge;
    const f32 rho = std::sqrt(-(ground * ground) + r * r);
    const f32 topRho = std::sqrt(topRho2);
    return {top - r, rho + topRho, r - ground, rho};
}

const agl::ShaderProgram& GetDefault(const RmSkyGround& sky, s32 index) { return *sky.GetProgram(index).pVariations->pDefault; }
const agl::ShaderProgram& GetFirst(const RmSkyGround& sky, s32 index) { return sky.GetProgram(index).pVariations->pPrograms[0]; }

/// The program, and the sky's dimensions block as its first
void BindBakeProgram(agl::DrawHolder& holder, const agl::ShaderProgram& program, RmSkyGround& sky) {
    agl::record::BindProgram(program, holder);
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(sky.GetDimsBlock(), holder, program.GetUniformBlockLocation(0), 0);
}

/// A ring copy of the constants as the program's second block
template <typename T>
void BindConstants(agl::DrawHolder& holder, const agl::ShaderProgram& program, const T& constants) {
    agl::UniformBlock* pBlock = nullptr;
    agl::UniformRing::Allocate(pBlock, &constants, sizeof(T));
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(*pBlock, holder, program.GetUniformBlockLocation(1), 0);
}

/// The view's sampler `index` shows the texture, bound at the slot
void BindViewTexture(agl::DrawHolder& holder, const agl::ShaderProgram& program, EnvSkyFogSettings& view, u32 index, u32 slot,
                     const agl::TextureData& texture) {
    view.samplers[index].Show(texture);
    agl::record::BindTexture(program, holder, slot, AsSampler(view.samplers[index]));
}

/// After the draws into a texture: they are done before it is read, and the buffer's targets are free
void EndBakePass(agl::DrawHolder& holder, EnvSkyFogSettings& view) {
    agl::record::BarrierStages stages;
    stages.flags = agl::record::BarrierStages::Fragments;
    agl::record::BarrierWithShaders(holder, stages);
    view.usedTargets = 0;
}

}  // namespace

void BakeSky(RmSkyGround& sky, agl::DrawHolder& holder, u32 viewSlot) {
    constexpr u32 kTexture_Transmittance = 0;
    EnvSkyFogSettings& view = sky.pFogSettings[viewSlot < sky.viewCount ? viewSlot : 0];
    agl::RenderBuffer& buffer = view.GetBuffer();
    const u32 layerCount = sky.altitudeSamples;

    agl::DrawState state;
    agl::record::Initialize(state);
    for (s32 i = 0; i < 2; ++i) {
        agl::DrawStateBlend& blend = state.blend[i];
        blend.colorEquation = blend.alphaEquation = static_cast<u8>(nn::gfx::BlendEquation::Add);
        blend.srcColor = blend.srcAlpha = blend.dstColor = blend.dstAlpha = static_cast<u8>(nn::gfx::BlendFunc::One);
    }
    state.alphaTest = 0;
    state.depthTest = 0;
    state.depthWrite = 0;

    BakeConstants constants;
    constants.rayleigh = sky.rayleigh;
    constants.mie = sky.mie;
    constants.symmetricalPropertyMie = sky.bakeSymmetricalPropertyMie;
    constants.heightRayleigh = sky.heightRayleigh;
    constants.heightMie = sky.heightMie;
    BakeAddConstants addConstants;
    addConstants.rayleigh = sky.rayleigh;
    addConstants.mie = sky.mie;
    addConstants.symmetricalPropertyMie = sky.bakeSymmetricalPropertyMie;

    agl::DynamicTextureDesc desc;
    desc.pName = "Single Irradiance";
    desc.format = agl::TextureFormat::R16_G16_B16_A16_Float;
    desc.type = agl::DynamicTextureShape::Type_2d;
    desc.width = sky.irradianceWidth;
    desc.height = sky.irradianceHeight;
    desc.flags = agl::DynamicTextureDescFlag::Unk2;
    agl::DynamicTexture* pIrradiance = &agl::record::AllocateTexture(holder, desc, engine::TexturePlace::SkyBakeIrradiance);
    desc.type = agl::DynamicTextureShape::Type_3d;
    desc.width = sky.sunZenithAngleSamples * sky.sunViewAngleSamples;
    desc.height = sky.viewZenithAngleSamples;
    desc.depth = layerCount;
    desc.pName = "Single Scattering Rayleigh";
    agl::DynamicTexture* pRayleigh = &agl::record::AllocateTexture(holder, desc, engine::TexturePlace::SkyBakeRayleigh);
    desc.pName = "Single Scattering Mie";
    agl::DynamicTexture* pMie = &agl::record::AllocateTexture(holder, desc, engine::TexturePlace::SkyBakeMie);
    desc.pName = "delta J";
    agl::DynamicTexture* pDeltaJ = &agl::record::AllocateTexture(holder, desc, engine::TexturePlace::SkyBakeDeltaJ);

    state.flags = 0;
    agl::record::Apply(state, holder);

    // the sky's irradiance cleared
    ShowTarget(holder, view, sky.GetTexture428(), 0, 0, kTarget_New);
    agl::record::BeginTargets(buffer, holder, kAllTargets);
    gsys::DrawFullTexture(holder, *agl::GetPrimitiveTexture(agl::PrimitiveTexture::Zero2D), {});
    agl::record::PopTarget(buffer, holder);
    EndBakePass(holder, view);

    // the transmittance
    ShowTarget(holder, view, sky.GetTexture238(), 0, 0, kTarget_New);
    agl::record::BeginTargets(buffer, holder, kAllTargets);
    {
        const agl::ShaderProgram& program = GetDefault(sky, RmSkyGround::Program_BakeTransmittance);
        BindBakeProgram(holder, program, sky);
        BindConstants(holder, program, constants);
        DrawScreenQuad(holder);
    }
    agl::record::PopTarget(buffer, holder);
    EndBakePass(holder, view);

    // the ground's direct irradiance
    ShowTarget(holder, view, *pIrradiance, 0, 0, kTarget_New);
    agl::record::BeginTargets(buffer, holder, kAllTargets);
    {
        const agl::ShaderProgram& program = GetDefault(sky, RmSkyGround::Program_BakeIrradiance);
        BindBakeProgram(holder, program, sky);
        BindConstants(holder, program, constants);
        agl::record::BindTexture(program, holder, kTexture_Transmittance, AsSampler(sky.GetTexture238()));
        DrawScreenQuad(holder);
    }
    agl::record::PopTarget(buffer, holder);
    EndBakePass(holder, view);

    // single scattering, Rayleigh's and Mie's at once, a layer at a time
    f32 fraction = 0.0f;
    {
        const agl::ShaderProgram& program = GetDefault(sky, RmSkyGround::Program_BakeScattering);
        BindBakeProgram(holder, program, sky);
        agl::record::BindTexture(program, holder, kTexture_Transmittance, AsSampler(sky.GetTexture238()));
        for (u32 layer = 0; layer < layerCount; ++layer) {
            ShowTarget(holder, view, *pRayleigh, layer, 0, layer == 0 ? kTarget_New : kTarget_Clear);
            ShowTarget(holder, view, *pMie, layer, 1, 0);
            agl::record::BeginTargets(buffer, holder, kAllTargets);
            constants.layer = CalcLayer(sky, layer, fraction);
            BindConstants(holder, program, constants);
            DrawScreenQuad(holder);
            agl::record::PopTarget(buffer, holder);
        }
        EndBakePass(holder, view);
    }

    // the sky's scattering: the single
    {
        const agl::ShaderProgram& program = GetDefault(sky, RmSkyGround::Program_BakeAddScattering);
        agl::record::BindProgram(program, holder);
        BindViewTexture(holder, program, view, 0, 2, *pRayleigh);
        BindViewTexture(holder, program, view, 1, 3, *pMie);
        agl::record::ResolveProgram(program.state.lock, program);
        agl::record::BindBlock(sky.GetDimsBlock(), holder, program.GetUniformBlockLocation(0), 0);
        for (u32 layer = 0; layer < layerCount; ++layer) {
            ShowTarget(holder, view, sky.GetTexture330(), layer, 0, layer == 0 ? kTarget_New : kTarget_Clear);
            agl::record::BeginTargets(buffer, holder, kAllTargets);
            addConstants.layer = CalcLayer(sky, layer, fraction);
            addConstants.layerFraction = fraction;
            BindConstants(holder, program, addConstants);
            DrawScreenQuad(holder);
            agl::record::PopTarget(buffer, holder);
        }
        EndBakePass(holder, view);
    }

    for (u32 order = 0; order < sky.scatteringOrders; ++order) {
        state.flags = 0;
        agl::record::Apply(state, holder);

        // the scattering density (delta J), from the last order's scattering and irradiance
        {
            const agl::ShaderProgram& program = order == 0 ? GetDefault(sky, RmSkyGround::Program_BakeScatteringDensity)
                                                           : GetFirst(sky, RmSkyGround::Program_BakeScatteringDensity);
            BindBakeProgram(holder, program, sky);
            agl::record::BindTexture(program, holder, kTexture_Transmittance, AsSampler(sky.GetTexture238()));
            BindViewTexture(holder, program, view, 0, 1, *pIrradiance);
            BindViewTexture(holder, program, view, 1, 3, *pRayleigh);
            BindViewTexture(holder, program, view, 2, 4, *pMie);
            for (u32 layer = 0; layer < layerCount; ++layer) {
                ShowTarget(holder, view, *pDeltaJ, layer, 0, layer == 0 ? kTarget_New : kTarget_Clear);
                agl::record::BeginTargets(buffer, holder, kAllTargets);
                constants.layer = CalcLayer(sky, layer, fraction);
                BindConstants(holder, program, constants);
                DrawScreenQuad(holder);
                agl::record::PopTarget(buffer, holder);
                EndBakePass(holder, view);
            }
        }

        // the ground's indirect irradiance (the constants' layer the last one's)
        {
            const agl::ShaderProgramVariations& variations = *sky.GetProgram(RmSkyGround::Program_BakeIrradiance).pVariations;
            const u32 index = order != 0 ? 1u : 0u;
            const agl::ShaderProgram& program = variations.pPrograms[index < variations.count ? index : 0];
            BindBakeProgram(holder, program, sky);
            agl::record::BindTexture(program, holder, kTexture_Transmittance, AsSampler(sky.GetTexture238()));
            BindViewTexture(holder, program, view, 0, 3, *pRayleigh);
            BindViewTexture(holder, program, view, 1, 4, *pMie);
            ShowTarget(holder, view, *pIrradiance, 0, 0, kTarget_New);
            agl::record::BeginTargets(buffer, holder, kAllTargets);
            BindConstants(holder, program, constants);
            DrawScreenQuad(holder);
            agl::record::PopTarget(buffer, holder);
            EndBakePass(holder, view);
        }

        // this order's scattering, from the density
        {
            const agl::ShaderProgram& program = GetFirst(sky, RmSkyGround::Program_BakeScattering);
            BindBakeProgram(holder, program, sky);
            agl::record::BindTexture(program, holder, kTexture_Transmittance, AsSampler(sky.GetTexture238()));
            BindViewTexture(holder, program, view, 0, 2, *pDeltaJ);
            for (u32 layer = 0; layer < layerCount; ++layer) {
                ShowTarget(holder, view, *pRayleigh, layer, 0, layer == 0 ? kTarget_New : kTarget_Clear);
                agl::record::BeginTargets(buffer, holder, kAllTargets);
                constants.layer = CalcLayer(sky, layer, fraction);
                BindConstants(holder, program, constants);
                DrawScreenQuad(holder);
                agl::record::PopTarget(buffer, holder);
            }
            EndBakePass(holder, view);
        }

        // added to the sky's scattering
        state.flags = nn::util::ToUnderlying(agl::DrawState::BlendTarget::Target0);
        agl::record::Apply(state, holder);
        {
            const agl::ShaderProgram& program = GetFirst(sky, RmSkyGround::Program_BakeAddScattering);
            agl::record::BindProgram(program, holder);
            BindViewTexture(holder, program, view, 0, 2, *pRayleigh);
            agl::record::ResolveProgram(program.state.lock, program);
            agl::record::BindBlock(sky.GetDimsBlock(), holder, program.GetUniformBlockLocation(0), 0);
            for (u32 layer = 0; layer < layerCount; ++layer) {
                ShowTarget(holder, view, sky.GetTexture330(), layer, 0, layer == 0 ? kTarget_New : kTarget_Clear);
                agl::record::BeginTargets(buffer, holder, 0);
                addConstants.layer = CalcLayer(sky, layer, fraction);
                addConstants.layerFraction = fraction;
                BindConstants(holder, program, addConstants);
                DrawScreenQuad(holder);
                agl::record::PopTarget(buffer, holder);
            }
            EndBakePass(holder, view);
        }

        // and the irradiance to the sky's
        {
            const agl::ShaderProgram& program = sky.GetProgram(RmSkyGround::Program_BakeAddIrradiance);
            agl::record::BindProgram(program, holder);
            BindViewTexture(holder, program, view, 0, 0, *pIrradiance);
            agl::record::ResolveProgram(program.state.lock, program);
            agl::record::BindBlock(sky.GetDimsBlock(), holder, program.GetUniformBlockLocation(0), 0);
            BindConstants(holder, program, addConstants);
            ShowTarget(holder, view, sky.GetTexture428(), 0, 0, kTarget_New);
            agl::record::BeginTargets(buffer, holder, 0);
            DrawScreenQuad(holder);
            agl::record::PopTarget(buffer, holder);
            EndBakePass(holder, view);
        }
    }

    if (NN_UTIL_HAS_ANY(sky.flags, RmSkyGroundFlag::FillTables)) {
        state.flags = 0;
        state.colorMask = (state.colorMask & ~kColorMaskAll) | kColorMaskRgb;
        agl::record::Apply(state, holder);
        const FillColor fill;
        for (u32 layer = 0; layer < layerCount; ++layer) {
            ShowTarget(holder, view, sky.GetTexture330(), layer, 0, layer == 0 ? kTarget_New : kTarget_Clear);
            agl::record::BeginTargets(buffer, holder, 0);
            agl::record::FillColorLayer(holder, sky.GetTexture330(), fill.color, layer);
            agl::record::PopTarget(buffer, holder);
        }
        EndBakePass(holder, view);
        ShowTarget(holder, view, sky.GetTexture428(), 0, 0, kTarget_New);
        agl::record::BeginTargets(buffer, holder, 0);
        agl::record::FillColor(holder, sky.GetTexture428().shape, fill.color);
        agl::record::PopTarget(buffer, holder);
        EndBakePass(holder, view);
    }

    agl::record::FreeTexture(pIrradiance);
    agl::record::FreeTexture(pDeltaJ);
    agl::record::FreeTexture(pRayleigh);
    agl::record::FreeTexture(pMie);
}

namespace {

/// The texture's storage as the CPU sees it: null without a block, its pool or the pool's mapping
u8* GetStorage(const agl::TextureData& texture) {
    const agl::GPUMemBlockBase* pBlock = texture.memory.pBlock;
    if (pBlock == nullptr || pBlock->GetMemoryPool() == nullptr) return nullptr;
    u8* pBase = static_cast<u8*>(pBlock->GetMemoryPool()->GetCpuAddress());
    return pBase != nullptr ? pBase + texture.memory.offset : nullptr;
}

void CopyTablePart(const agl::TextureData& texture, const void* pPart, u64 size) {
    u8* pStorage = GetStorage(texture);
    // DEVIATION(sky-tables-host-texels): the part goes to the host's image of the texture, and the storage stays unwritten
    if (ounce::HandOverStorageTexels(pStorage, pPart, size)) {
        OUNCE_DEVIATION(sky-tables-host-texels);
        return;
    }
    std::memcpy(pStorage, pPart, size);
}

/// The CPU's cache of the texture's storage written back, where its pool is CPU-cached, and of its second memory
void FlushTable(const agl::TextureData& texture) {
    agl::detail::FlushCpuCache(texture.memory.pPool, texture.memory.offset, texture.shape.size);
    if (texture.secondMemory.pPool != nullptr) texture.secondMemory.FlushCpuCache(texture.shape.secondSize);
}

}  // namespace

bool CopySkyTables(RmSkyGround& sky, const void* pPart238, u64 size238, const void* pPart330, u64 size330,
                   const void* pPart428, u64 size428) {
    if (sky.texture238.shape.size != size238) return false;
    if (sky.texture330.shape.size != size330 || sky.texture428.shape.size != size428) return false;
    CopyTablePart(sky.texture238, pPart238, size238);
    CopyTablePart(sky.texture330, pPart330, size330);
    CopyTablePart(sky.texture428, pPart428, size428);
    FlushTable(sky.texture238);
    FlushTable(sky.texture330);
    FlushTable(sky.texture428);
    WriteSkyDimsBlock(sky);
    sky.flags = sky.flags & ~(RmSkyGroundFlag::TablesKept | RmSkyGroundFlag::WriteDims);
    return true;
}

}  // namespace gsys
