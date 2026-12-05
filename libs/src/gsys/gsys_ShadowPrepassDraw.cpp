#include <algorithm>
#include <cmath>

#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_TextureDraw.h"
#include "agl/agl_UniformRing.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_ScenePhaseParts.h"
#include "gsys/gsys_ScreenSpaceOcclusion.h"
#include "gsys/gsys_ShadowPrepass.h"
#include "nn/gfx/gfx_Enum.h"

namespace gsys {

namespace {

using agl::record::ShownTexture;
using scene::ReceiverWithMode;

constexpr s32 kMaxCascades = 3;

/// A texture matrix of the world's space, for the view's
nn::util::MatrixRowMajor4x4f FromView(const nn::util::MatrixRowMajor4x4f& matrix, const nn::util::MatrixRowMajor4x3f& viewToWorld) {
    nn::util::MatrixRowMajor4x4f result;
    for (s32 row = 0; row < 4; row++) {
        const f32* pRow = matrix.m[row];
        for (s32 column = 0; column < 4; column++) {
            const f32 turned = std::fma(viewToWorld.m[2][column], pRow[2],
                                        std::fma(viewToWorld.m[1][column], pRow[1], viewToWorld.m[0][column] * pRow[0]));
            result.m[row][column] = (column == 3 ? pRow[3] : 0.0f) + turned;
        }
    }
    return result;
}

void GetTexelSize(f32 (&out)[2], const ShownTexture& texture) {
    out[0] = 1.0f / static_cast<f32>(texture.GetWidth());
    out[1] = 1.0f / static_cast<f32>(texture.GetHeight());
}

const ShownTexture& GetShownTexture(const void* pTexture) { return agl::record::GetShown(*static_cast<const agl::DynamicTexture*>(pTexture)); }

void WaitForFragments(agl::DrawHolder& holder) {
    scene::Barrier(holder, nn::gfx::BarrierBit_OrderFragments | nn::gfx::BarrierBit_InvalidateTexture);
}

void WaitForTexture(agl::DrawHolder& holder, const agl::RegisteredTextureData& texture) {
    agl::record::Barrier(holder, reinterpret_cast<const agl::record::BarrierTarget&>(texture), {nn::gfx::BarrierBit_OrderFragments});
}

void ApplyPlainState(agl::DrawHolder& holder, const u32* pColorMask) {
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags &= ~1u;
    if (pColorMask != nullptr) state.colorMask = (state.colorMask & ~0xfu) | *pColorMask;
    agl::record::Apply(holder, state);
}

class PrepassDraw {
public:
    PrepassDraw(agl::DrawHolder& holder, RmViewRecord& view, RenderPassConfigEntry& entry, ReceiverWithMode& receiver)
        : m_Holder(holder),
          m_View(view),
          m_Entry(entry),
          m_Receiver(receiver),
          m_Record(receiver.GetRecord(view.viewSlot)) {}

    void SetSun(const SunShadow& sun, f32 splitOffset);
    void SetStatic(const SunShadowModule& shadow);
    void SetSsOcclusion(const SunShadowModule& shadow);
    void SetEdgeAdjust();
    void Draw(const DepthShadowParam& param);

private:
    const agl::ShaderProgram& ChooseProgram(bool readsLinear) const;
    u32 GetStaticOption() const;
    bool ReadsSsOcclusion() const { return (m_Receiver.prepassFlags & 1) != 0 && m_Record.pSsOcclusion != nullptr; }
    void ApplyState();
    void DrawShadow(bool readsLinear);
    void Blur();
    void DrawHalf();
    void Begin(agl::RenderBuffer& buffer);
    void BlurInto(agl::RenderBuffer& buffer, agl::TextureSamplerData& source, s32 kind, bool isFirst);
    void Copy(agl::RenderBuffer& buffer, agl::TextureSamplerData& source, f32 scale);

    agl::DrawHolder& m_Holder;
    RmViewRecord& m_View;
    RenderPassConfigEntry& m_Entry;
    ReceiverWithMode& m_Receiver;
    ShadowPrepassRecord& m_Record;
};

/// (f_80657340)
void PrepassDraw::SetSun(const SunShadow& sun, f32 splitOffset) {
    for (s32 i = 0; i < kMaxCascades; i++) {
        const bool isUsed = i < sun.cascadeCount;
        m_Record.values.cascades[i] =
            FromView(isUsed ? sun.GetRecord(i).texMatrix : nn::util::MatrixRowMajor4x4f{}, m_Record.viewToWorld);
        m_Record.values.splits[i] = isUsed ? sun.pCascadeNear[i + 1] - splitOffset : 0.0f;
    }
    m_Record.pMap = static_cast<const agl::RegisteredTextureData*>(sun.target.pSampledView);
    m_Record.cascadeCount = sun.cascadeCount;
    GetTexelSize(m_Record.values.mapTexelSize, GetShownTexture(m_Record.pMap));
}

/// (f_83569a60)
void PrepassDraw::SetStatic(const SunShadowModule& shadow) {
    if (m_Receiver.hasStatic != 1 || (m_Receiver.staticIsApart & 1) != 0) return;
    const f32(&boxMin)[3] = shadow.staticShadowBoxMin;
    const f32(&boxMax)[3] = shadow.staticShadowBoxMax;
    const bool isEmpty = boxMin[0] > boxMax[0] || boxMin[1] > boxMax[1] || boxMin[2] > boxMax[2];
    const bool isOn = (shadow.flags & SunShadowModule::Flag_StaticDepthShadow) != 0 && shadow.pParam->enableStaticDepthShadow == 1 && !isEmpty;
    const auto& draw = reinterpret_cast<const StaticShadowDraw&>(shadow.staticShadowDraw);
    nn::util::MatrixRowMajor4x4f nowhere = {};
    nowhere.m[3][3] = 1.0f;
    ShadowPrepassValues& values = m_Record.values;
    values.staticUnk140 = isOn ? shadow.unkE24 : 0.0f;
    values.staticUnk14c = isOn ? shadow.unkE28 : 0.0f;
    const void* pMap = isOn ? draw.sampler : scene::GetSystemTextures().pShadow;
    m_Record.pStaticMap = static_cast<agl::TextureSamplerData*>(const_cast<void*>(pMap));
    m_Record.staticMode = isOn ? draw.mode : 0;
    values.staticShadow = FromView(isOn ? draw.texMatrix : nowhere, m_Record.viewToWorld);
}

void PrepassDraw::SetSsOcclusion(const SunShadowModule& shadow) {
    constexpr u32 kSsOcclusion = 1;
    const DepthShadowParam& param = *shadow.pParam;
    const bool isOn = param.createSsOcclusion == 1 && param.freeSsOcclusion == 1 && shadow.pSsOcclusion != nullptr &&
                      shadow.pSsOcclusion->isOn.ref() == 1;
    if (isOn) {
        m_Receiver.prepassFlags |= kSsOcclusion;
        m_Record.pSsOcclusion = &shadow.pSsOcclusion->GetView(m_View.viewSlot).sampler;
    } else {
        m_Receiver.prepassFlags &= ~kSsOcclusion;
    }
}

void PrepassDraw::SetEdgeAdjust() {
    const bool isMade = (m_Entry.flags8 & RenderPassConfigEntry::Flag4_EdgeAdjust) != 0;
    m_Record.pEdgeAdjust = isMade ? &agl::DepthBufferDraw::Get(m_Entry.depthBuffer).edgeAdjust : nullptr;
}

/// (f_80657560)
void PrepassDraw::Draw(const DepthShadowParam& param) {
    agl::DepthLevel(&levels)[agl::DepthLevel::Count] = agl::DepthBufferDraw::Get(m_Entry.depthBuffer).levels;
    const bool readsLinear = (param.prepassReadsRawDepth & 1) == 0 && (m_Entry.flags8 & RenderPassConfigEntry::Flag8_Full) != 0;
    const auto& rawDepth = reinterpret_cast<const agl::TargetData&>(levels[0].depthTarget);
    const auto& source = reinterpret_cast<const agl::TargetData&>(levels[m_Receiver.depthKind != 0 ? 1 : 0].depthTarget);

    agl::record::LocalDepthTarget depthTarget;
    auto& depth = reinterpret_cast<agl::TargetData&>(depthTarget.Get());
    constexpr u32 kAllDirty = 0x7fffffff;
    depthTarget.SetTexture(&source.texture);
    depth.dirty = kAllDirty;
    depth.layer = source.layer;
    depth.level = source.level;
    depth.flags = source.flags;
    depth.zcullSize = source.zcullSize;
    depth.zcullAlignment = source.zcullAlignment;
    depth.zcullMemory = source.zcullMemory;
    if (m_Receiver.testsDepth == 1) m_Record.buffer.SetRenderTargetDepth(&depthTarget.Get());

    const ShownTexture& shown = GetShownTexture(&source.texture);
    m_Receiver.AllocateTextures(m_Holder, m_View.viewSlot, shown.GetWidth(), shown.GetHeight());
    m_Record.depthSampler.Show(readsLinear ? levels[0].kinds[agl::DepthLevel::Linear].samplers[0] : rawDepth.texture);
    if (m_Record.pMap != nullptr) m_Record.mapSampler.Show(*m_Record.pMap);

    Begin(m_Record.buffer);
    ApplyState();
    DrawShadow(readsLinear);
    agl::record::PopTarget(m_Holder);
    WaitForTexture(m_Holder, GetShownTexture(m_Record.pTexture));

    if (m_Receiver.hasTemporary == 1) Blur();
    if (m_Receiver.hasHalf == 1) {
        DrawHalf();
        WaitForTexture(m_Holder, m_Record.target.texture);
    }
    agl::record::FreeTexture(m_Record.pTemporary);
    if (m_Receiver.hasHalf == 1) {
        for (void*& pHalf : m_Record.pHalves) agl::record::FreeTexture(pHalf);
    }
}

void PrepassDraw::ApplyState() {
    constexpr u8 kGreater = 5;
    constexpr u8 kLess = 2;
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = m_Receiver.testsDepth == 1;
    state.depthWrite = 0;
    if (m_Receiver.testsDepth == 1) state.depthFunc = m_Record.isDepthReversed == 1 ? kLess : kGreater;
    state.flags &= ~1u;
    agl::record::Apply(m_Holder, state);
}

u32 PrepassDraw::GetStaticOption() const {
    constexpr u32 kOptions[] = {1, 3, 0};   // by the static shadow's mode
    if (m_Receiver.hasStatic == 0) return 0;
    if ((m_Receiver.staticIsApart & 1) != 0) return 2;
    return kOptions[m_Record.staticMode < std::size(kOptions) ? m_Record.staticMode : 0];
}

const agl::ShaderProgram& PrepassDraw::ChooseProgram(bool readsLinear) const {
    constexpr s32 kProgram = 165;
    constexpr u32 kUnk5e8Count = 3;
    enum Option : u32 { Option_Cascades, Option_Static, Option_Unk5e8, Option_Unk448, Option_SsOcclusion, Option_Linear };
    const agl::ShaderProgramVariations& programs = *agl::record::GetSystemProgram(kProgram).pVariations;
    s32 cascades = m_Record.pMap != nullptr ? m_Record.cascadeCount : 0;
    if (m_Receiver.cascadeCount != 0) cascades = m_Receiver.cascadeCount;
    const u32 unk5e8 = m_Receiver.hasUnk5c8 == 1 && m_Receiver.unk5e8 < kUnk5e8Count ? m_Receiver.unk5e8 + 1 : 0;
    const u32 ssOcclusion = !ReadsSsOcclusion() ? 0 : m_Record.pEdgeAdjust != nullptr ? 2 : 1;

    u32 variation = static_cast<u32>(cascades) * programs.GetOptionStride(Option_Cascades);
    variation += GetStaticOption() * programs.GetOptionStride(Option_Static);
    variation += unk5e8 * programs.GetOptionStride(Option_Unk5e8);
    if (m_Receiver.hasUnk448 != 0) variation += programs.GetOptionStride(Option_Unk448);
    variation += ssOcclusion * programs.GetOptionStride(Option_SsOcclusion);
    if (readsLinear) variation += programs.GetOptionStride(Option_Linear);
    return *programs.GetVariation(static_cast<u32>(std::max(static_cast<s32>(variation), 0)));
}

void PrepassDraw::DrawShadow(bool readsLinear) {
    enum Slot : u32 { Slot_Depth, Slot_SsOcclusion, Slot_EdgeAdjust, Slot_Map, Slot_StaticMap, Slot_Unke38, Slot_Unke40 };
    struct Values {
        f32 unk00[4] = {1.0f, 1.0f, 1.0f, 1.0f};
        f32 texelSize[2] = {};
        f32 unk18[2] = {};
        f32 unk20 = 0.0f;
        u32 unused[3] = {};
    };
    static_assert(sizeof(Values) == 0x30);
    constexpr f32 kHalf = 0.5f;

    const agl::ShaderProgram& program = ChooseProgram(readsLinear);
    agl::record::BindProgram(m_Holder, program);
    const auto bindTexture = [&](Slot slot, agl::TextureSamplerData& sampler) {
        agl::record::BindTexture(m_Holder, program, slot, reinterpret_cast<agl::TextureSampler&>(sampler));
    };
    if (ReadsSsOcclusion()) {
        bindTexture(Slot_SsOcclusion, *m_Record.pSsOcclusion);
        if (m_Record.pEdgeAdjust != nullptr) bindTexture(Slot_EdgeAdjust, *m_Record.pEdgeAdjust);
    }
    bindTexture(Slot_Depth, m_Record.depthSampler);
    bindTexture(Slot_Map, m_Record.mapSampler);
    if (m_Record.pStaticMap != nullptr) bindTexture(Slot_StaticMap, *m_Record.pStaticMap);
    if (m_Record.pUnke38 != nullptr && m_Record.pUnke40 != nullptr) {
        bindTexture(Slot_Unke38, *m_Record.pUnke38);
        bindTexture(Slot_Unke40, *m_Record.pUnke40);
    }

    Values values;
    if (m_Receiver.isXHalved == 1) values.unk00[0] = kHalf;
    if (m_Receiver.isZHalved == 1) values.unk00[2] = kHalf;
    GetTexelSize(values.texelSize, GetShownTexture(m_Record.pTexture));
    std::copy_n(m_View.unk54c0, 2, values.unk18);
    values.unk20 = m_Receiver.unk5a8 != 0.0f ? m_Receiver.unk5a8 : m_Record.moreValues.unk004;
    const auto bindValues = [&](u32 slot, const auto& data) {
        const agl::UniformBlock& block = agl::GetUniformRing().Allocate(&data, sizeof data);
        agl::record::ResolveProgram(program.state.lock, program);
        agl::record::BindBlock(m_Holder, block, program.GetUniformBlockLocation(slot), 0);
    };
    bindValues(0, values);
    bindValues(1, m_Record.values);
    bindValues(2, m_Record.moreValues);

    // (the members' names are guesses: this mesh is the unit rectangle)
    agl::record::BindVertexStates(m_Holder, agl::record::GetShapeVertexArrays().sphere);
    agl::record::BindVertexBuffers(m_Holder, agl::record::GetShapeVertexArrays().sphere);
    const auto& indices = reinterpret_cast<const agl::IndexStream&>(agl::record::GetShapeMeshes().sphere);
    agl::record::DrawIndices(m_Holder, indices, indices.primitive, 1);
}

void PrepassDraw::Begin(agl::RenderBuffer& buffer) {
    agl::record::BeginTargets(m_Holder, buffer, 0);
    agl::record::SetViewport(m_Holder, agl::record::MakeViewport(buffer), buffer);
}

/// One direction of a blur (f_809ebf80)
void PrepassDraw::BlurInto(agl::RenderBuffer& buffer, agl::TextureSamplerData& source, s32 kind, bool isFirst) {
    constexpr s32 kProgram_Blur = 16;
    constexpr s32 kUnkBit = 1;
    constexpr f32 kOne[2] = {1.0f, 1.0f};
    constexpr f32 kZero[2] = {};
    Begin(buffer);
    const agl::Viewport viewport = agl::record::MakeViewport(buffer);
    agl::record::TextureDraw draw;
    draw.pSampler = &source;
    draw.pViewport = &viewport;
    draw.pScale = kOne;
    draw.pPosition = kZero;
    const s32 variation = (isFirst ? 2 : 0) | kind << 2 | kUnkBit;
    const agl::ShaderProgram& program =
        *agl::record::GetSystemProgram(kProgram_Blur).pVariations->GetVariation(static_cast<u32>(std::max(variation, 0)));
    agl::record::BindProgram(m_Holder, program);
    agl::record::DrawTexture(m_Holder, program, draw);
    agl::record::PopTarget(m_Holder);
}

void PrepassDraw::Copy(agl::RenderBuffer& buffer, agl::TextureSamplerData& source, f32 scale) {
    const agl::Viewport viewport = agl::record::MakeViewport(buffer);
    const f32 scales[2] = {scale, scale};
    constexpr f32 kZero[2] = {};
    agl::record::TextureDraw draw;
    draw.pSampler = &source;
    draw.pViewport = &viewport;
    draw.pScale = scales;
    draw.pPosition = kZero;
    agl::record::CopyTexture(m_Holder, draw);
    agl::record::PopTarget(m_Holder);
}

/// The picture is blurred in both directions, each time through the temporary one (f_83569da0)
void PrepassDraw::Blur() {
    constexpr u32 kColor1 = 1u << 1;
    constexpr u32 kColor2 = 1u << 2;
    const bool blursSecond = ((m_Receiver.blursUnk448 | ~m_Receiver.hasUnk448) & 1) != 0;
    const u32 colorMask = m_Receiver.hasUnk568 | (blursSecond ? kColor1 : 0u) | kColor2;
    ApplyPlainState(m_Holder, &colorMask);
    for (s32 i = 0; i < m_Receiver.blurCount; i++) {
        BlurInto(m_Record.temporaryBuffer, m_Record.sampler, m_Receiver.blurKind, true);
        agl::record::Barrier(m_Holder, m_Record.temporaryBuffer, {nn::gfx::BarrierBit_OrderFragments});
        BlurInto(m_Record.buffer, m_Record.temporarySampler, m_Receiver.blurKind, false);
        agl::record::Barrier(m_Holder, m_Record.buffer, {nn::gfx::BarrierBit_OrderFragments});
    }
}

/// The picture's second level is made: it is reduced and blurred (f_8356a160)
void PrepassDraw::DrawHalf() {
    constexpr f32 kHalf = 0.5f;
    constexpr f32 kQuarter = 0.25f;
    constexpr f32 kTwice = 2.0f;
    constexpr u32 kDirty_Lod = 8;
    const bool isReduced = m_Receiver.isHalfReduced != 0;
    agl::RenderBuffer& half = m_Record.halfBuffers[1];
    WaitForFragments(m_Holder);
    Begin(half);
    ApplyPlainState(m_Holder, nullptr);
    {
        agl::record::Sampler sampler(false);
        sampler.Set(m_Record.pTexture);
        auto& data = reinterpret_cast<agl::TextureSamplerData&>(sampler.Get());
        data.desc.maxLod = 0.0f;
        data.dirty |= kDirty_Lod;
        Copy(half, data, isReduced ? kQuarter : kHalf);
    }
    WaitForFragments(m_Holder);

    for (s32 i = 0; i < m_Receiver.halfBlurCount; i++) {
        BlurInto(m_Record.halfBuffers[0], m_Record.halfSamplers[1], m_Receiver.halfBlurKind, true);
        WaitForFragments(m_Holder);
        const bool isLast = i == m_Receiver.halfBlurCount - 1;
        BlurInto(isLast && !isReduced ? m_Record.levelBuffer : half, m_Record.halfSamplers[0], m_Receiver.halfBlurKind, false);
        WaitForFragments(m_Holder);
    }
    if ((m_Receiver.isHalfReduced & 1) != 0) {
        WaitForTexture(m_Holder, m_Record.levelTarget.texture);
        Begin(m_Record.levelBuffer);
        Copy(m_Record.levelBuffer, m_Record.halfSamplers[1], kTwice);
    }
    WaitForTexture(m_Holder, m_Record.levelTarget.texture);
}

const SunShadow* GetSunShadow(const SunShadowModule& shadow, u32 viewSlot) {
    const bool isOverridden = (shadow.overrideEnable & 1) != 0 && static_cast<s32>(viewSlot) == shadow.overrideMaskView;
    const u32 index = isOverridden ? static_cast<u8>(shadow.overrideShadowView) : viewSlot;
    return shadow.pShadows == nullptr ? nullptr : &shadow.pShadows[index < shadow.shadowCount ? index : 0];
}

}  // namespace

void DrawShadowPrepass(SunShadowModule& shadow, agl::DrawHolder& holder, RmViewRecord& view, RenderPassConfig& config) {
    if (shadow.pParam->writeLightDirection != 1 || shadow.pLightReceiver == nullptr || shadow.pLightReceiver->flags != 1) return;
    auto& receiver = static_cast<ReceiverWithMode&>(*shadow.pLightReceiver);
    PrepassDraw draw(holder, view, config.GetEntry(view.viewSlot), receiver);
    if (const SunShadow* pSun = GetSunShadow(shadow, view.viewSlot)) {
        draw.SetSun(*pSun, (shadow.overrideEnable & 1) != 0 ? shadow.splitOffset : 0.0f);
    }
    draw.SetStatic(shadow);
    draw.SetSsOcclusion(shadow);
    draw.SetEdgeAdjust();
    draw.Draw(*shadow.pParam);
    scene::SetTexture(view, scene::kTexture_LightDirection, &receiver.GetRecord(view.viewSlot).shownSampler);
}

}  // namespace gsys
