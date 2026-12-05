#include "gsys/gsys_FrameOutput.h"

#include <algorithm>

#include "agl/agl_DepthBufferDraw.h"
#include "agl/agl_DrawRecord.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_TextureDraw.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_GameLayer3D.h"
#include "gsys/gsys_Smaa.h"
#include "nn/gfx/gfx_Enum.h"

namespace gsys {

namespace {

constexpr u32 kNoColor = 0xf;   // the colour mask's bits of target 0
constexpr u32 kAlpha = 8;

template <typename T>
T& GetObject(const void* pAddress) { return **static_cast<T* const*>(pAddress); }

void DrawScreenQuad(agl::DrawHolder& holder) {
    const agl::VertexArray& quad = agl::record::GetShapeVertexArrays().screenQuad;
    agl::record::BindVertexStates(holder, quad);
    agl::record::BindVertexBuffers(holder, quad);
    const auto& mesh = reinterpret_cast<const agl::IndexStream&>(agl::record::GetShapeMeshes().screenQuad);
    agl::record::DrawIndices(holder, mesh, mesh.primitive, 1);
}

/// The texture on the whole target, with a bound program (draw_fullscreen_quad)
void DrawWholeTexture(agl::DrawHolder& holder, const agl::ShaderProgram& program, agl::TextureSamplerData& sampler) {
    constexpr u32 kConstant_Size = 1;
    constexpr u16 k1dArray = 3;
    const u32 least = sampler.shape.type == k1dArray ? sampler.shape.height : 1u;
    const auto width = static_cast<f32>(std::max<u32>(sampler.shape.width, 1));
    const auto height = static_cast<f32>(std::max<u32>(sampler.shape.height, least));
    const f32 size[4] = {width, height, 1.0f / width, 1.0f / height};
    agl::record::SetConstant(holder, program, kConstant_Size, size, sizeof size);
    agl::record::BindTexture(holder, program, 0, reinterpret_cast<agl::TextureSampler&>(sampler));
    DrawScreenQuad(holder);
}

agl::DrawState MakePlainState() {
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags &= ~1u;
    return state;
}

class FrameOutput {
public:
    FrameOutput(RenderPipeline& pipeline, agl::DrawHolder& holder, RmViewRecord& view)
        : m_Pipeline(pipeline),
          m_Config(*pipeline.pPassConfig),
          m_Holder(holder),
          m_View(view),
          m_Entry(m_Config.GetEntry(view.viewSlot)),
          m_Target(reinterpret_cast<agl::RenderBuffer&>(m_Entry.preToneTarget)) {}

    void Draw(const FrameOutputState& state);
    void FreeTextures();
    void KeepForTurn();

private:
    bool HasFilter() const;
    bool HasLayer() const;
    void DrawFilter(agl::RenderBuffer& buffer, const agl::Viewport& viewport);
    void DrawLayer();
    void Copy();
    bool HasAlphaInFormat() const;
    void DrawDepthAsAlpha();
    agl::TextureSamplerData& GetColor() const { return reinterpret_cast<agl::TextureSamplerData&>(m_Entry.blurTextureA); }

    RenderPipeline& m_Pipeline;
    RenderPassConfig& m_Config;
    agl::DrawHolder& m_Holder;
    RmViewRecord& m_View;
    RenderPassConfigEntry& m_Entry;
    agl::RenderBuffer& m_Target;
};

bool FrameOutput::HasFilter() const {
    return m_Pipeline.pDeferredOptions->toneGateA == 1 && m_Pipeline.toneGateValue > 0.0f && m_Pipeline.toneGateC != 0;
}

bool FrameOutput::HasLayer() const {
    const ToneMappingGate& gate = *m_Pipeline.pToneGate;
    return m_Pipeline.pDeferredOptions->toneGateB == 1 && (gate.viewMask & 1u << (m_View.viewSlot & 31u)) != 0 && gate.enable != 0;
}

void FrameOutput::Draw(const FrameOutputState& state) {
    const bool hasFilter = HasFilter();
    if (hasFilter) {
        DrawFilter(m_Target, m_Entry.preToneViewport);
    } else if (HasLayer()) {
        DrawLayer();
    } else {
        const bool isDone = (state.isSmaaDrawn && !state.hasToneTarget) ||
                            (m_Pipeline.flags2ee1 & RenderPipeline::Flag2ee1_ToneMapped) != 0 ||
                            (m_Entry.flags & RenderPassConfigEntry::Flag_ToneMappedTarget) == 0;
        if (!isDone) {
            if (state.needsBarrier) {
                const auto& color = reinterpret_cast<const agl::RenderBuffer*>(m_View.pViewport)->GetRenderTargetColor(0)->GetTexture();
                agl::record::Barrier(m_Holder, *static_cast<const agl::record::BarrierTarget*>(static_cast<const void*>(color)),
                                     {nn::gfx::BarrierBit_OrderFragments});
            }
            Copy();
        }
    }
    const bool isForced = (m_Config.flags & RenderPassConfig::Flag_ForceTone) != 0;
    if (!isForced || HasAlphaInFormat() || (m_View.flags & RmViewRecord::Flag_Unk3) != 0) return;
    DrawDepthAsAlpha();
}

/// The game's: a filter of the picture that no scene has used yet (what it makes is not known)
void FrameOutput::DrawFilter(agl::RenderBuffer& buffer, const agl::Viewport& viewport) {
    struct Arguments {
        agl::RenderBuffer* pBuffer = nullptr;
        const agl::Viewport* pViewport = nullptr;       // +0x08
        agl::TextureSamplerData* pColor = nullptr;      // +0x10
        u64 unk18[6] = {};
        f32 unk48 = 1.0f;                               // +0x48
        u32 unk4c = 0;
    } arguments;
    static_assert(NN_OFFSETOF(Arguments, unk48) == 0x48);
    arguments.pBuffer = &buffer;
    arguments.pViewport = &viewport;
    arguments.pColor = &GetColor();
    DrawFrameFilter(m_Pipeline.frameFilter, m_Holder, m_View.viewSlot, &arguments);
}

void FrameOutput::DrawLayer() {
    auto& layer = reinterpret_cast<SmaaLayer&>(m_Pipeline.smaaLayer);
    layer.Draw(m_Holder, {reinterpret_cast<agl::DynamicTexture*>(&GetColor()), &m_Target, &m_Entry.preToneViewport});
}

/// The picture as it is, into the output of another size or with a gamma (f_836c4530)
void FrameOutput::Copy() {
    struct SystemPrograms {
        struct List {
            u8 reserved000[0x8a8] = {};
            const agl::ShaderProgramVariations* pOutput = nullptr;   // +0x8a8
        };
        u8 reserved00[0x40] = {};
        const List* pList = nullptr;   // +0x40
    };
    constexpr u32 kAsked = RenderPassConfigEntry::Flag_ToneMappedTarget | RenderPassConfigEntry::Flag_LinearDepth;
    constexpr u32 kVariation_Gamma = 2;
    if ((m_Entry.flags & kAsked) != kAsked) return;
    agl::record::SetViewport(m_Holder, m_Entry.preToneViewport, m_Target);
    agl::record::BeginTargets(m_Holder, m_Target, 0);

    const agl::ShaderProgramVariations& programs = *GetObject<SystemPrograms>(engine::GetAddresses().pSystemPrograms).pList->pOutput;
    const bool hasGamma = (m_Entry.flags & RenderPassConfigEntry::Flag_GammaCopy) != 0;
    const agl::ShaderProgram& program = *programs.GetVariation(hasGamma ? programs.pOptions[0].stride * kVariation_Gamma : 0u);
    agl::DrawState state = MakePlainState();
    state.flags = 0;
    agl::record::Apply(m_Holder, state);
    agl::record::BindProgram(m_Holder, program);
    agl::record::BindTexture(m_Holder, program, 0, reinterpret_cast<agl::TextureSampler&>(GetColor()));
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(m_Holder, m_Entry.halfColorBlock, program.GetUniformBlockLocation(0), 0);
    DrawScreenQuad(m_Holder);
    agl::record::PopTarget(m_Holder);
}

/// (f_836c4c10)
bool FrameOutput::HasAlphaInFormat() const {
    constexpr u64 kFormats = 0x900c40000000;
    constexpr u32 kFormatCount = 0x30;
    return m_Entry.colorFormat < kFormatCount && (kFormats >> m_Entry.colorFormat & 1) != 0;
}

/// The raw depth into the view's target, then the colour's alpha into the output's
void FrameOutput::DrawDepthAsAlpha() {
    constexpr s32 kProgram_Copy = 41;
    constexpr s32 kProgram_Fill = 42;
    constexpr u32 kConstant_Color = 9;
    constexpr f32 kColor[4] = {1.0f, 0.0f, 0.0f, 1.0f};
    agl::DrawState state = MakePlainState();
    state.colorMask |= kNoColor;
    agl::record::Apply(m_Holder, state);
    agl::record::BeginView(m_Holder, reinterpret_cast<const agl::record::ViewTargets&>(m_View));
    const agl::ShaderProgram& copy = *agl::record::GetSystemProgram(kProgram_Copy).pVariations->pPrograms;
    agl::record::BindProgram(m_Holder, copy);
    DrawWholeTexture(m_Holder, copy, agl::DepthBufferDraw::Get(m_Entry.depthBuffer).levels[0].kinds[agl::DepthLevel::Raw].samplers[1]);
    if (m_View.pViewport != nullptr) agl::record::PopTarget(m_Holder);
    if (HasFilter()) {
        DrawFilter(const_cast<agl::RenderBuffer&>(reinterpret_cast<const agl::RenderBuffer&>(*m_View.pViewport)), *m_View.pViewport528);
    }

    agl::record::SetViewport(m_Holder, m_Entry.preToneViewport, m_Target);
    agl::record::BeginTargets(m_Holder, m_Target, 0);
    state.colorMask = (state.colorMask & ~kNoColor) | kAlpha;
    agl::record::Apply(m_Holder, state);
    const agl::ShaderProgram& fill = *agl::record::GetSystemProgram(kProgram_Fill).pVariations->pPrograms;
    agl::record::BindProgram(m_Holder, fill);
    agl::record::SetConstant(m_Holder, fill, kConstant_Color, kColor, sizeof kColor);
    DrawWholeTexture(m_Holder, fill, GetColor());
    agl::record::PopTarget(m_Holder);
}

/// (f_80273520)
void FrameOutput::FreeTextures() {
    constexpr u32 kAll = 0xffffffff;
    FreeViewTargets(&m_Config, m_View.viewSlot, kAll);
    agl::DepthBufferDraw& depth = agl::DepthBufferDraw::Get(m_Entry.depthBuffer);
    const auto getRawDepth = [&](u32 level) -> void*& { return depth.levels[level].kinds[agl::DepthLevel::Raw].pTexture; };
    agl::record::FreeTexture(m_Entry.pColorTexture);
    agl::record::FreeTexture(m_Entry.pHalfColorTexture);
    agl::record::FreeTexture(m_Entry.pTexture44b0);
    agl::record::FreeTexture(getRawDepth(0));
    const bool isHalfFreed = (depth.flags & agl::DepthBufferDraw::Flag_Half) == 0 || (getRawDepth(2) == nullptr && getRawDepth(1) == nullptr);
    if ((depth.flags & agl::DepthBufferDraw::Flag_Pyramid) != 0 && isHalfFreed) depth.pyramid.Release();
    agl::record::FreeTexture(m_Entry.pAntiAliasingTexture);
    m_Entry.flags &= ~RenderPassConfigEntry::Flag_HasSceneDepth;
}

/// A view that is not drawn in every frame keeps a copy of the output, which it shows until its next turn (f_80278ef0)
void FrameOutput::KeepForTurn() {
    constexpr u32 kUnk28 = 1;   // of the desc (meaning U)
    constexpr s32 kProgram = 50;
    enum Constant : u32 { Constant_Scale = 5, Constant_Unk6 = 6, Constant_Position = 7 };
    constexpr f32 kHalf = 0.5f;
    const u32 slot = m_View.viewSlot;
    ViewTurn& turn = m_Pipeline.pViewTurns[slot < static_cast<u32>(m_Pipeline.viewTurnCount) ? slot : 0];
    if (turn.state != ViewTurn::State_Turn) return;

    const agl::ViewportBounds& bounds = m_Entry.preToneViewport.bounds;
    const f32* pArea = m_Target.GetPhysicalArea();
    const f32 areaWidth = pArea[2] - pArea[0];
    const f32 areaHeight = pArea[3] - pArea[1];
    const bool isTurned = agl::record::IsTurned(m_Entry.preToneViewport);
    const f32 sizeX = bounds.x1 - bounds.x0;
    const f32 sizeY = bounds.y1 - bounds.y0;
    const f32 width = areaWidth * ((isTurned ? sizeY : sizeX) / m_Target.GetVirtualWidth());
    const f32 height = areaHeight * ((isTurned ? sizeX : sizeY) / m_Target.GetVirtualHeight());
    const auto [left, top] = agl::record::CalcTurnedCorner(m_Entry.preToneViewport, m_Target);
    const f32 x = pArea[0] + areaWidth * (left / m_Target.GetVirtualWidth());
    const f32 y = pArea[1] + areaHeight * (top / m_Target.GetVirtualHeight());

    const auto& output = reinterpret_cast<const agl::TargetData*>(m_Target.GetRenderTargetColor(0))->texture;
    turn.sampler.Show(output);
    agl::DynamicTextureDesc desc;
    desc.pName = "copy";
    desc.format = output.format;
    desc.width = static_cast<u32>(width);
    desc.height = static_cast<u32>(height);
    desc.unk28 = kUnk28;
    agl::record::FreeTexture(turn.pPrevious);
    agl::DynamicTexture& kept = agl::record::AllocateTexture(m_Holder, desc, engine::TexturePlace::FrameCopy, false);
    turn.pPrevious = &kept;
    auto& target = *reinterpret_cast<agl::TargetData*>(const_cast<agl::RenderTargetColor*>(turn.buffer.GetRenderTargetColor(0)));
    target.Show(kept, target.level, target.layer);
    turn.buffer.SetPhysicalArea(0.0f, 0.0f, width, height);
    turn.buffer.SetVirtualSize(width, height);

    const agl::Viewport viewport = agl::record::MakeViewport(turn.buffer);
    agl::record::SetViewport(m_Holder, viewport, turn.buffer);
    agl::record::BeginTargets(m_Holder, turn.buffer, 1);
    agl::record::Apply(m_Holder, MakePlainState());
    const f32 scale[2] = {width / areaWidth, height / areaHeight};
    const f32 position[2] = {kHalf - (kHalf - x / areaWidth) / scale[0], -(kHalf - (kHalf - y / areaHeight) / scale[1])};
    constexpr f32 kZero[2] = {};
    const agl::ShaderProgram& program = agl::record::GetSystemProgram(kProgram);
    agl::record::BindProgram(m_Holder, program);
    agl::record::SetConstant(m_Holder, program, Constant_Scale, scale, sizeof scale);
    agl::record::SetConstant(m_Holder, program, Constant_Unk6, kZero, sizeof kZero[0]);
    agl::record::SetConstant(m_Holder, program, Constant_Position, position, sizeof position);
    agl::record::TextureDraw draw;
    draw.pSampler = &turn.sampler;
    draw.pViewport = &viewport;
    draw.pScale = scale;
    draw.pPosition = kZero;
    agl::record::DrawTexture(m_Holder, program, draw);
    agl::record::PopTarget(m_Holder);
    turn.sampler.Show(kept);
}

}  // namespace

void DrawFrameOutput(RenderPipeline& pipeline, agl::DrawHolder& holder, RmViewRecord& view, const FrameOutputState& state) {
    FrameOutput output(pipeline, holder, view);
    output.Draw(state);
    output.FreeTextures();
    output.KeepForTurn();
}

}  // namespace gsys
