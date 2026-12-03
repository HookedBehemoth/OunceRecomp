#include "gsys/gsys_SkinShading.h"

#include <algorithm>
#include <cfloat>
#include <cstring>

#include "agl/agl_DepthBufferDraw.h"
#include "agl/agl_GpuEvent.h"
#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_TextureDraw.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_PassKeyDraw.h"
#include "gsys/gsys_RenderPipeline.h"
#include "nvn/nvn_Procs.h"

namespace gsys {

namespace {

using agl::record::ShownTexture;
using engine::TexturePlace;

constexpr u32 kFormat = 0x1a;
constexpr u32 kOtherFormat = 0x2c;
constexpr u32 kTextureOption = 4;   // (DynamicTextureDesc::unk30, meaning unknown)
constexpr u32 kTargetBarrier = 0x12;
constexpr u32 kL2Cache = 0x100;
constexpr u32 kUsedTarget0 = 1;
constexpr u32 kClearTarget0 = 1;
constexpr u32 kItem_Skin = 1u << 24;
constexpr u32 kItem_SkinSoftEdge = 1u << 25;
constexpr u32 kItem_Skin26 = 1u << 26;

template <typename T>
T& GetObject(const void* pAddress) { return **static_cast<T* const*>(pAddress); }

void WaitForTexture(agl::DrawHolder& holder, const agl::GPUMemAddress& memory) {
    if (memory.pPool == nullptr) return;
    const bool takesL2 = (agl::GetRenderManager().barrierFlags & agl::RenderManager::BarrierFlag_L2Cache) != 0;
    nvn::GetProcs().CommandBufferBarrier(holder.pCommands, takesL2 ? kTargetBarrier | kL2Cache : kTargetBarrier);
}

agl::TextureSamplerData& GetData(agl::record::Sampler& sampler) { return reinterpret_cast<agl::TextureSamplerData&>(sampler.Get()); }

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
    struct Programs {
        struct List {
            u8 unk00[0x80] = {};
            const agl::ShaderProgram* pKernel = nullptr;   // +0x80
        };
        u8 unk00[0x10] = {};
        const List* pList = nullptr;   // +0x10
    };
    constexpr u32 kOptionX = 2;
    constexpr u32 kKernelShift = 2;
    const auto& programs = GetObject<Programs>(engine::GetAddresses().pAglPrograms);
    const u32 variation = option | (isX ? kOptionX : 0) | kernel << kKernelShift;
    const agl::ShaderProgram& program = *programs.pList->pKernel->pVariations->GetVariation(variation);
    agl::record::BindProgram(holder, program);
    agl::record::DrawTexture(holder, program, draw);
}

agl::record::TextureDraw MakeDraw(agl::record::Sampler& sampler, const agl::Viewport& viewport, u32 level) {
    agl::record::TextureDraw draw;
    draw.pSampler = &GetData(sampler);
    draw.pViewport = &viewport;
    draw.pScale = static_cast<const f32*>(engine::GetAddresses().pBlitUnkA);      // 1, 1
    draw.pPosition = static_cast<const f32*>(engine::GetAddresses().pBlitUnkB);   // 0, 0
    draw.level = static_cast<s32>(level);
    return draw;
}

void ApplyPlainState(agl::DrawHolder& holder) {
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags = 0;
    agl::record::Apply(holder, state);
}

/// The list waits for the copy of the view's depth (f_8028c690)
void WaitForDepthCopy(agl::DrawHolder& holder, RenderPassConfigEntry& entry) {
    struct FrameCounter {
        u8 unk00[0xc] = {};
        u32 frame = 0;   // +0xc
    };
    const engine::Calls& calls = engine::GetCalls();
    if (GetObject<FrameCounter>(engine::GetAddresses().pFrameCounter).frame != entry.depthEventFrame) return;
    agl::GpuEventManager& manager = agl::GpuEventManager::Get();
    calls.lock_mutex(&entry.depthEventMutex);
    if (entry.depthEvent == -1) {
        entry.depthEventValue = static_cast<u32>(agl::GpuEventManager::TakeValue());
        entry.depthEvent = static_cast<s16>(manager.TakeEvent());
    }
    calls.unlock_mutex(&entry.depthEventMutex);
    manager.Wait(holder, static_cast<u16>(entry.depthEvent), entry.depthEventValue);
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
            const u32 first = HasFlag(SkinShading::Flag_OneTexture) && HasFlag(SkinShading::Flag_Quarter) ? 1 : 0;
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
    bool HasFlag(u32 flag) const { return (m_Pass.flags & flag) != 0; }
    ShownTexture& GetViewDepth() const {
        auto& depths = reinterpret_cast<agl::DepthBufferDraw&>(m_Entry.depthBuffer);
        return agl::record::GetShown(depths.levels[0].GetDepthTarget());
    }

    void ChooseDepth() {
        m_pDepth = &GetViewDepth();
        if (!HasFlag(SkinShading::Flag_DepthCopy)) return;
        WaitForDepthCopy(m_Holder, m_Entry);
        if (m_Entry.pDepthCopy != nullptr) m_pDepth = &GetShown(m_Entry.pDepthCopy);
    }

    void* AllocateTexture(const char* pName, TexturePlace place, u32 width, u32 height, u32 levels, u32 option) {
        agl::DynamicTextureDesc desc;
        desc.pName = pName;
        const bool isOther = HasFlag(SkinShading::Flag_OtherFormat) && !HasFlag(SkinShading::Flag_OtherFormatOff);
        desc.format = isOther ? kOtherFormat : kFormat;
        desc.width = width;
        desc.height = height;
        desc.mipLevels = levels;
        desc.unk30 = option;
        return &agl::record::AllocateTexture(m_Holder, desc, place);
    }

    void Allocate() {
        constexpr u16 kType_1dArray = 3;
        const agl::DynamicTextureShape& shape = m_pDepth->shape;
        const u32 width = std::max<u32>(shape.width, 1);
        const u32 height = shape.type == kType_1dArray ? shape.height : std::max<u32>(shape.height, 1);
        const bool isOneTexture = HasFlag(SkinShading::Flag_OneTexture);
        const bool isQuarter = HasFlag(SkinShading::Flag_Quarter);
        if (HasFlag(SkinShading::Flag_Levels | SkinShading::Flag_LevelsB)) {
            m_LevelCount = 2;
        } else {
            m_LevelCount = isOneTexture && isQuarter ? 2 : 1;
        }
        m_Reduction = isQuarter ? 2 : 1;
        const u32 shift = isQuarter && !isOneTexture ? 2 : 1;

        m_pFull = nullptr;
        if (isOneTexture) {
            m_pFull = AllocateTexture("skin_shading", TexturePlace::SkinShadingLevels, width, height, m_LevelCount + 1, 0);
            m_Result.pTexture = m_pFull;
        }
        m_pBlur0 = AllocateTexture("Blur0", TexturePlace::SkinBlur0, width >> shift, height >> shift, m_LevelCount, kTextureOption);
        m_pBlur1 = AllocateTexture("Blur1", TexturePlace::SkinBlur1, width >> shift, height >> shift, m_LevelCount, kTextureOption);
        m_pReduced = AllocateTexture("Reduce", TexturePlace::SkinReduce, width >> shift, height >> shift, m_LevelCount, kTextureOption);
        if (m_pFull == nullptr) {
            m_pFull = AllocateTexture("skin_shading", TexturePlace::SkinShading, width, height, 1, 0);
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
        agl::record::SetUpTargets(m_Holder, buffer.buffer, buffer.viewport, kUsedTarget0, kClearTarget0, MakeClearValues());
    }

    void DrawKey(const char* pName, u32 itemMask) {
        constexpr u32 kPassByte = 0xb;
        constexpr s32 kTableIndex = 0xf;
        constexpr u64 kPassFlags = 0x2800008;
        constexpr u64 kWholeQueue = 0xffffffff00000000ull;   // start 0, count -1
        PassKeyWords words;
        words.itemMask = itemMask;
        words.passByte = kPassByte;
        words.tableIndex = kTableIndex;
        words.passFlags = kPassFlags;
        words.pName = pName;
        PassCallKey call;
        const engine::Addresses& addresses = engine::GetAddresses();
        InitPassKey(call.key, words, reinterpret_cast<u64>(addresses.pViewportVtable) + agl::kVirtualTableHeader);
        const u64 delegate[4] = {reinterpret_cast<u64>(addresses.pEmptyDelegateVirtuals) + agl::kVirtualTableHeader, 0, 0, 0};
        std::memcpy(&call.key.perShapeDraw, delegate, sizeof(delegate));
        call.key.registeredMask = m_View.pQueues->registeredMask;
        SetPassKeyRects(call.key, m_Entry.scissor, m_Entry.viewport);
        SetPassKeyChannels(call.key, m_Config.channelByte, m_Config.channelByte8);
        call.pQueue = m_View.pQueues;
        call.range = kWholeQueue;
        engine::GetCalls().pass_key_draw(&m_View, &m_Holder, &call);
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
        agl::record::SetViewport(m_Holder, buffer.viewport, buffer.buffer);
        SetUp(buffer);
        const bool hasSoftEdge = HasFlag(SkinShading::Flag_SoftEdge);
        const u32 items = kItem_Skin | (hasSoftEdge ? 0 : kItem_SkinSoftEdge) | (HasFlag(SkinShading::Flag_Item26) ? kItem_Skin26 : 0);
        DrawKey("Model(SkinShadingRenderer)", items);
        if (hasSoftEdge) {
            agl::record::LocalDepthTarget ownDepth;
            agl::record::LocalBuffer ownBuffer;
            agl::record::SetTargetTexture(ownDepth.Get(), GetViewDepth());
            ownBuffer.SetSize(size);
            ownBuffer.buffer.SetRenderTargetColor(0, &color.Get());
            ownBuffer.buffer.SetRenderTargetDepth(&ownDepth.Get());
            agl::record::BeginTargets(m_Holder, ownBuffer.buffer, 0);
            DrawKey("Model(SkinShadingRenderer SoftEdge)", kItem_SkinSoftEdge);
            agl::record::PopTarget(m_Holder);
        }
        agl::record::PopTarget(m_Holder);
    }

    /// A blurred level from the one before
    void DrawLevel(agl::record::Sampler& source, u32 level, const SkinShading::Level& settings) {
        const void* pTarget = HasFlag(SkinShading::Flag_OneTexture) ? m_pFull : m_pBlur0;
        if (settings.blurCount != 0) pTarget = m_pReduced;
        agl::record::LocalColorTarget target;
        agl::record::LocalBuffer buffer;
        agl::record::SetTargetTexture(target.Get(), GetShown(pTarget));
        target.Get().SetMipLevel(level);
        buffer.SetSize(agl::record::GetSize(target.Get()));
        buffer.buffer.SetRenderTargetColor(0, &target.Get());
        agl::record::SetViewport(m_Holder, buffer.viewport, buffer.buffer);
        WaitForTexture(m_Holder, GetData(source).memory);
        SetUp(buffer);
        {
            const bool readsLevel = HasFlag(SkinShading::Flag_OneTexture) && !HasFlag(SkinShading::Flag_Quarter);
            const u32 sourceLevel = readsLevel ? level : 0;
            agl::record::Sampler sampler(GetData(source));
            SetLevel(sampler, sourceLevel);
            ApplyPlainState(m_Holder);
            agl::record::DrawReducedTexture(m_Holder, MakeDraw(sampler, buffer.viewport, sourceLevel), m_Reduction, 1.0f);
        }
        End(target);
        if (settings.blurCount != 0) DrawBlur(buffer, target, level, settings);
        if (HasFlag(SkinShading::Flag_Border)) DrawBorder(buffer, level);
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
        const u32 option = HasFlag(SkinShading::Flag_KernelOption) ? 1 : 0;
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

            if (HasFlag(SkinShading::Flag_OneTexture) && i == count - 1) {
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
        agl::record::BeginTargets(m_Holder, buffer.buffer, 0);
        const f32* pColor = level == 0 ? static_cast<const f32*>(engine::GetAddresses().pFirstLevelBorder) : kLaterLevel;
        if (HasFlag(SkinShading::Flag_TransparentBorder)) pColor = kTransparent;
        agl::Viewport viewport = buffer.viewport;
        viewport.bounds = agl::CalcViewportBounds(buffer.buffer.GetVirtualWidth(), buffer.buffer.GetVirtualHeight(), agl::GetViewportMode());
        agl::record::ClearTarget(m_Holder, buffer.buffer, 0, agl::record::ClearFlag::Color, {pColor, 1.0f, kStencil}, viewport);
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
    if ((flags & Flag_On) == 0) {
        struct SystemTextures {
            u8 unk00[0x18] = {};
            const ShownTexture* pBlack = nullptr;   // +0x18
        };
        static_assert(NN_OFFSETOF(SystemTextures, pBlack) == 0x18);
        result.sampler.Show(*GetObject<SystemTextures>(engine::GetAddresses().pSystemTextures).pBlack);
        return;
    }
    Renderer(*this, result, holder, view, config).Draw();
}

}  // namespace gsys
