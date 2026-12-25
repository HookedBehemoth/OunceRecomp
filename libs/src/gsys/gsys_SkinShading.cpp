#include "gsys/gsys_SkinShading.h"
#include "agl/agl_OcclusionDepth.h"
#include "nn/util/util_MinMax.h"

#include <algorithm>
#include <cfloat>
#include <cstring>

#include "agl/agl_DepthBufferDraw.h"
#include "agl/agl_GpuEvent.h"
#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_TextureDraw.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_PassJobs.h"
#include "gsys/gsys_PassKeyDraw.h"
#include "gsys/gsys_RenderPipeline.h"
#include "nn/gfx/gfx_CommandBuffer.h"

namespace gsys {

namespace {

constexpr agl::DynamicTextureDescFlag kTextureFlags = agl::DynamicTextureDescFlag::Unk2;
using agl::record::ShownTexture;
using engine::TexturePlace;

constexpr u32 kTargetBarrier = 0x12;
constexpr u32 kL2Cache = 0x100;
constexpr u32 kUsedTarget0 = 1;
constexpr u32 kClearTarget0 = 1;
constexpr u32 kItem_Skin = 1u << 24;
constexpr u32 kItem_SkinSoftEdge = 1u << 25;
constexpr u32 kItem_Skin26 = 1u << 26;

void WaitForTexture(agl::DrawHolder& holder, const agl::GPUMemAddress& memory) {
    if (memory.pPool == nullptr) return;
    const bool takesL2 = (agl::GetRenderManager().barrierFlags & agl::RenderManager::BarrierFlag_L2Cache) != 0;
    nn::gfx::CommandBuffer(holder.pCommands).Barrier(takesL2 ? kTargetBarrier | kL2Cache : kTargetBarrier);
}

agl::TextureSamplerData& GetData(agl::record::Sampler& sampler) { return sampler.Get(); }

/// Only the level is read
void SetLevel(agl::record::Sampler& sampler, u32 level) {
    constexpr u8 kMipNone = 1;
    constexpr u32 kDirty = 0xd;
    agl::TextureSamplerData& data = GetData(sampler);
    data.desc.mipFilter = kMipNone;
    data.desc.minLod = data.desc.maxLod = static_cast<f32>(level);
    data.desc.lodBias = 0.0f;
    data.dirty |= kDirty;
}

/// (the same pass as gsys_DeferredLighting.cpp's)
void DrawKernel(agl::DrawHolder& holder, const agl::record::TextureDraw& draw, u32 kernel, u32 option, bool isX) {
    constexpr u32 kOptionX = 2;
    constexpr u32 kKernelShift = 2;
    const u32 variation = option | (isX ? kOptionX : 0) | kernel << kKernelShift;
    const agl::ShaderProgram& program = *agl::record::GetSystemProgramVariations(agl::SystemShaderProgram::ImageFilterGaussian).GetVariation(variation);
    agl::record::BindProgram(program, holder);
    agl::record::DrawTexture(holder, program, draw);
}

agl::record::TextureDraw MakeDraw(agl::record::Sampler& sampler, const agl::Viewport& viewport, u32 level) {
    agl::record::TextureDraw draw;
    draw.pSampler = &GetData(sampler);
    draw.pViewport = &viewport;
    draw.pScale = engine::pUnitScale;      // 1, 1
    draw.pPosition = engine::pZeroPosition;   // 0, 0
    draw.level = static_cast<s32>(level);
    return draw;
}

void ApplyPlainState(agl::DrawHolder& holder) {
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags = 0;
    agl::record::Apply(state, holder);
}

/// The list waits for the copy of the view's depth (f_8028c690)
void WaitForDepthCopy(agl::DrawHolder& holder, RenderPassConfigEntry& entry) {
    if (entry.depthEvent.IsOfThisFrame()) entry.depthEvent.Wait(holder);
}

/// One run of the pass for a view
class Renderer {
public:
    Renderer(const SkinShading& pass, SkinShading::View& result, agl::DrawHolder& holder, RmViewRecord& view, RenderPassConfig& config)
        : m_Pass(pass), m_Result(result), m_Holder(holder), m_View(view), m_Config(config), m_Entry(config.GetEntry(view.viewSlot)) {}

    void Draw() {
        ChooseDepth();
        Allocate();
        DrawModels();
        {
            agl::record::Sampler source(false);
            GetData(source).Show(GetShown(m_pFull));
            const u32 first = HasFlag(SkinShadingFlag::OneTexture) && HasFlag(SkinShadingFlag::Quarter) ? 1 : 0;
            for (u32 level = first; level < m_LevelCount; level++) {
                DrawLevel(source, level, m_Pass.levels[level - first]);
                m_Reduction = 1;
                GetData(source).Show(GetShown(m_Result.pTexture));
            }
            agl::record::FreeTexture(m_pReduced);
            agl::record::FreeTexture(m_pBlur1);
            if (m_pFull != m_Result.pTexture) agl::record::FreeTexture(m_pFull);
            if (m_pBlur0 != m_Result.pTexture) agl::record::FreeTexture(m_pBlur0);
            m_Result.sampler.Show(GetShown(m_Result.pTexture));
        }
    }

private:
    static const ShownTexture& GetShown(const void* pTexture) {
        return agl::record::GetShown(*static_cast<const agl::DynamicTexture*>(pTexture));
    }
    bool HasFlag(SkinShadingFlag flag) const { return NN_UTIL_HAS_ANY(m_Pass.flags, flag); }
    ShownTexture& GetViewDepth() const {
        auto& depths = reinterpret_cast<agl::DepthBufferDraw&>(m_Entry.depthBuffer);
        return agl::record::GetShown(depths.levels[0].GetDepthTarget());
    }

    void ChooseDepth() {
        m_pDepth = &GetViewDepth();
        if (!HasFlag(SkinShadingFlag::DepthCopy)) return;
        WaitForDepthCopy(m_Holder, m_Entry);
        if (m_Entry.pDepthCopy != nullptr) m_pDepth = &GetShown(m_Entry.pDepthCopy);
    }

    void* AllocateTexture(const char* pName, TexturePlace place, u32 width, u32 height, u32 levels, agl::DynamicTextureDescFlag flags) {
        agl::DynamicTextureDesc desc;
        desc.pName = pName;
        const bool isOther = HasFlag(SkinShadingFlag::OtherFormat) && !HasFlag(SkinShadingFlag::OtherFormatOff);
        desc.format = isOther ? agl::TextureFormat::R16_G16_B16_A16_Float : agl::TextureFormat::R11_G11_B10_Float;
        desc.width = width;
        desc.height = height;
        desc.mipLevels = levels;
        desc.flags = flags;
        return &agl::record::AllocateTexture(m_Holder, desc, place);
    }

    void Allocate() {
        constexpr u16 kType_1dArray = 3;
        const agl::DynamicTextureShape& shape = m_pDepth->shape;
        const u32 width = nn::util::Max<u32>(shape.width, 1);
        const u32 height = shape.type == kType_1dArray ? shape.height : nn::util::Max<u32>(shape.height, 1);
        const bool isOneTexture = HasFlag(SkinShadingFlag::OneTexture);
        const bool isQuarter = HasFlag(SkinShadingFlag::Quarter);
        if (HasFlag(SkinShadingFlag::Levels | SkinShadingFlag::LevelsB)) {
            m_LevelCount = 2;
        } else {
            m_LevelCount = isOneTexture && isQuarter ? 2 : 1;
        }
        m_Reduction = isQuarter ? 2 : 1;
        const u32 shift = isQuarter && !isOneTexture ? 2 : 1;

        m_pFull = nullptr;
        if (isOneTexture) {
            m_pFull = AllocateTexture("skin_shading", TexturePlace::SkinShadingLevels, width, height, m_LevelCount + 1,
                                  agl::DynamicTextureDescFlag::None);
            m_Result.pTexture = m_pFull;
        }
        m_pBlur0 = AllocateTexture("Blur0", TexturePlace::SkinBlur0, width >> shift, height >> shift, m_LevelCount, kTextureFlags);
        m_pBlur1 = AllocateTexture("Blur1", TexturePlace::SkinBlur1, width >> shift, height >> shift, m_LevelCount, kTextureFlags);
        m_pReduced = AllocateTexture("Reduce", TexturePlace::SkinReduce, width >> shift, height >> shift, m_LevelCount, kTextureFlags);
        if (m_pFull == nullptr) {
            m_pFull = AllocateTexture("skin_shading", TexturePlace::SkinShading, width, height, 1,
                                  agl::DynamicTextureDescFlag::None);
            m_Result.pTexture = m_pBlur0;
        }
    }

    agl::RenderBufferClearValues MakeClearValues() const {
        agl::RenderBufferClearValues values;
        for (auto& color : values.colors) std::copy(m_Pass.clearColor, m_Pass.clearColor + 4, color);
        values.depth = 1.0f;
        return values;
    }

    void SetUp(agl::record::LocalBuffer& buffer) {
        agl::record::SetUpTargets(buffer.buffer, m_Holder, buffer.viewport, kUsedTarget0, kClearTarget0, MakeClearValues());
    }

    void DrawKey(const char* pName, u32 itemMask) {
        constexpr u32 kPassByte = 0xb;
        constexpr s32 kTableIndex = 0xf;
        constexpr PassWord kPassFlags = PassWord::NoDepthWrite | PassWord::JobMaskQueue | PassWord::JobMaskSel20;
        constexpr u64 kWholeQueue = 0xffffffff00000000ull;   // start 0, count -1
        PassKeyWords words;
        words.itemMask = itemMask;
        words.passByte = kPassByte;
        words.tableIndex = kTableIndex;
        words.passFlags = kPassFlags;
        words.pName = pName;
        PassCallKey call;
            InitPassKey(call.key, words, agl::record::GetViewportVirtuals());
        const u64 delegate[4] = {reinterpret_cast<u64>(engine::pEmptyShapeDraw), 0, 0, 0};
        std::memcpy(&call.key.perShapeDraw, delegate, sizeof(delegate));
        call.key.registeredMask = m_View.pQueues->registeredMask;
        SetPassKeyRects(call.key, m_Entry.targetBuffer.GetPhysicalArea(), m_Entry.viewport);
        SetPassKeyChannels(call.key, m_Config.channelByte, m_Config.channelByte8);
        call.pQueue = m_View.pQueues;
        call.range = kWholeQueue;
        DrawPassKey(m_View, m_Holder, call);
    }

    /// The shapes whose skin is lit, at the full size
    void DrawModels() {
        agl::record::LocalColorTarget color;
        agl::record::LocalDepthTarget depth;
        agl::record::LocalBuffer buffer;
        agl::record::SetTargetTexture(color.Get(), GetShown(m_pFull));
        agl::record::SetTargetTexture(depth.Get(), *m_pDepth);
        const agl::record::Size size = agl::record::GetSize(color.Get());
        buffer.SetSize(size);
        buffer.buffer.SetRenderTargetColor(0, &color.Get());
        buffer.buffer.SetRenderTargetDepth(&depth.Get());
        agl::record::SetViewport(buffer.viewport, m_Holder, buffer.buffer);
        SetUp(buffer);
        const bool hasSoftEdge = HasFlag(SkinShadingFlag::SoftEdge);
        const u32 items = kItem_Skin | (hasSoftEdge ? 0 : kItem_SkinSoftEdge) | (HasFlag(SkinShadingFlag::Item26)
                                                                                 ? kItem_Skin26 : 0);
        DrawKey("Model(SkinShadingRenderer)", items);
        if (hasSoftEdge) {
            agl::record::LocalDepthTarget ownDepth;
            agl::record::LocalBuffer ownBuffer;
            agl::record::SetTargetTexture(ownDepth.Get(), GetViewDepth());
            ownBuffer.SetSize(size);
            ownBuffer.buffer.SetRenderTargetColor(0, &color.Get());
            ownBuffer.buffer.SetRenderTargetDepth(&ownDepth.Get());
            agl::record::BeginTargets(ownBuffer.buffer, m_Holder, 0);
            DrawKey("Model(SkinShadingRenderer SoftEdge)", kItem_SkinSoftEdge);
            agl::record::PopTarget(m_Holder);
        }
        agl::record::PopTarget(m_Holder);
    }

    /// A blurred level from the one before
    void DrawLevel(agl::record::Sampler& source, u32 level, const SkinShading::Level& settings) {
        const void* pTarget = HasFlag(SkinShadingFlag::OneTexture) ? m_pFull : m_pBlur0;
        if (settings.blurCount != 0) pTarget = m_pReduced;
        agl::record::LocalColorTarget target;
        agl::record::LocalBuffer buffer;
        agl::record::SetTargetTexture(target.Get(), GetShown(pTarget));
        target.Get().SetMipLevel(level);
        buffer.SetSize(agl::record::GetSize(target.Get()));
        buffer.buffer.SetRenderTargetColor(0, &target.Get());
        agl::record::SetViewport(buffer.viewport, m_Holder, buffer.buffer);
        WaitForTexture(m_Holder, GetData(source).memory);
        SetUp(buffer);
        {
            const bool readsLevel = HasFlag(SkinShadingFlag::OneTexture) && !HasFlag(SkinShadingFlag::Quarter);
            const u32 sourceLevel = readsLevel ? level : 0;
            agl::record::Sampler sampler(GetData(source));
            SetLevel(sampler, sourceLevel);
            ApplyPlainState(m_Holder);
            agl::record::DrawReducedTexture(m_Holder, MakeDraw(sampler, buffer.viewport, sourceLevel), m_Reduction, 1.0f);
        }
        End(target);
        if (settings.blurCount != 0) DrawBlur(buffer, target, level, settings);
        if (HasFlag(SkinShadingFlag::Border)) DrawBorder(buffer, level);
    }

    void End(agl::record::LocalColorTarget& target) {
        agl::record::PopTarget(m_Holder);
        WaitForTexture(m_Holder, agl::record::GetShown(target.Get()).memory);
    }

    void DrawBlur(agl::record::LocalBuffer& buffer, agl::record::LocalColorTarget& target, u32 level, const SkinShading::Level& settings) {
        agl::record::Sampler samplerX(false);
        GetData(samplerX).Show(GetShown(m_pReduced));
        agl::record::Sampler samplerY(false);
        GetData(samplerY).Show(GetShown(m_pBlur1));
        SetLevel(samplerY, level);
        ApplyPlainState(m_Holder);
        const u32 option = HasFlag(SkinShadingFlag::KernelOption) ? 1 : 0;
        const s32 count = settings.blurCount;
        for (s32 i = 0; i < count; i++) {
            if (i == 1) {
                GetData(samplerX).Show(GetShown(m_pBlur0));
                SetLevel(samplerX, level);
            }
            agl::record::SetTargetTexture(target.Get(), GetShown(m_pBlur1));
            SetUp(buffer);
            DrawKernel(m_Holder, MakeDraw(samplerX, buffer.viewport, level), settings.kernel, option, true);
            End(target);

            if (HasFlag(SkinShadingFlag::OneTexture) && i == count - 1) {
                agl::record::SetTargetTexture(target.Get(), GetShown(m_pFull));
                target.Get().SetMipLevel(level + 1);
                const agl::record::Size size = agl::record::GetSize(target.Get());
                buffer.buffer.SetVirtualSize(size.width, size.height);
                buffer.buffer.SetPhysicalArea(0.0f, 0.0f, size.width, size.height);
            } else {
                agl::record::SetTargetTexture(target.Get(), GetShown(m_pBlur0));
            }
            SetUp(buffer);
            DrawKernel(m_Holder, MakeDraw(samplerY, buffer.viewport, level), settings.kernel, option, false);
            End(target);
        }
    }

    void DrawBorder(agl::record::LocalBuffer& buffer, u32 level) {
        constexpr f32 kLaterLevel[4] = {0.0f, 0.0f, 1.0f, 1.0f};
        constexpr f32 kTransparent[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        constexpr s32 kStencil = 0xff;
        agl::record::BeginTargets(buffer.buffer, m_Holder, 0);
        const f32* pColor = level == 0 ? engine::pFirstLevelBorder : kLaterLevel;
        if (HasFlag(SkinShadingFlag::TransparentBorder)) pColor = kTransparent;
        agl::Viewport viewport = buffer.viewport;
        viewport.bounds = agl::CalcViewportBounds(buffer.buffer.GetVirtualWidth(), buffer.buffer.GetVirtualHeight(), agl::s_ViewportMode);
        agl::record::ClearTarget(buffer.buffer, m_Holder, 0, agl::record::ClearFlag::Color, pColor, kStencil, viewport, 1.0f);
        agl::record::PopTarget(m_Holder);
    }

    const SkinShading& m_Pass;
    SkinShading::View& m_Result;
    agl::DrawHolder& m_Holder;
    RmViewRecord& m_View;
    RenderPassConfig& m_Config;
    RenderPassConfigEntry& m_Entry;
    const ShownTexture* m_pDepth = nullptr;
    void* m_pFull = nullptr;
    void* m_pBlur0 = nullptr;
    void* m_pBlur1 = nullptr;
    void* m_pReduced = nullptr;
    u32 m_LevelCount = 1;
    u32 m_Reduction = 1;
};

}  // namespace

void SkinShading::Draw(agl::DrawHolder& holder, RmViewRecord& view, RenderPassConfig& config) {
    View& result = GetView(view.viewSlot);
    if (!NN_UTIL_HAS_ANY(flags, SkinShadingFlag::On)) {
        result.sampler.Show(*agl::s_pPrimitiveTextures->Get(agl::PrimitiveTexture::Black2D));
        return;
    }
    Renderer(*this, result, holder, view, config).Draw();
}

}  // namespace gsys
