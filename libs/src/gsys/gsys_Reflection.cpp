#include "gsys/gsys_Reflection.h"

#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_TextureDraw.h"
#include "agl/agl_UniformRing.h"
#include "engine/engine_Calls.h"

namespace gsys {

namespace {

using engine::TexturePlace;

constexpr u32 kColorFormat = 0x1a;
constexpr u32 kDepthFormat = 0x5c;
constexpr u32 kColorAndDepth = 0x101;                  // (SetUpTargets' targets)
constexpr agl::record::BarrierStages kBarrier = {2};

template <typename T>
T& GetObject(const void* pAddress) { return **static_cast<T* const*>(pAddress); }

agl::TextureSamplerData& GetData(agl::record::Sampler& sampler) { return reinterpret_cast<agl::TextureSamplerData&>(sampler.Get()); }

/// The programs' uniform block (agl's of a depth buffer, with the pass's own values at its end)
struct Values {
    agl::DepthGridView view;
    f32 fade[2] = {};      // +0x240: scale and offset of the distance
    f32 unk248[2] = {};
    f32 texel[2] = {};     // +0x250: of the target, or the blur's step
    f32 unk258[2] = {};
};
static_assert(NN_OFFSETOF(Values, fade) == 0x240);
static_assert(sizeof(Values) == 0x260);

struct ModelsArgument {
    u32 viewSlot = 0;
    u32 unk04 = 0;
    agl::DrawHolder* pHolder = nullptr;
};

/// One run of the pass
class Renderer {
public:
    Renderer(Reflection& target, agl::DrawHolder& holder, u32 viewSlot, const agl::RenderBuffer& viewBuffer)
        : m_Target(target), m_Holder(holder), m_ViewSlot(viewSlot), m_ViewBuffer(viewBuffer),
          m_Record(target.pRecords[viewSlot < target.recordCount ? viewSlot : 0]),
          m_Sampler(reinterpret_cast<agl::TextureSamplerData&>(m_Record.texture)),
          m_Format(GetReflectionTargetFormat(target)) {
        MakeValues();
        const f32* area = viewBuffer.GetPhysicalArea();
        m_Width = CalcSize((area[2] - area[0]) * target.scaleX);
        m_Height = CalcSize((area[3] - area[1]) * target.scaleY);
    }

    void Draw() {
        void* pColor = Allocate("reflection_color", kColorFormat, TexturePlace::ReflectionColor);
        void* pDepth = Allocate("reflection_depth", kDepthFormat, TexturePlace::ReflectionDepth);
        m_Color.SetTexture(pColor);
        m_Depth.SetTexture(pDepth);
        m_Buffer.buffer.SetRenderTargetColor(0, &m_Color.Get());
        m_Buffer.buffer.SetRenderTargetDepth(&m_Depth.Get());
        DrawModels();
        const agl::ShaderProgram& program = DrawFaded(pColor, pDepth);
        agl::record::FreeTexture(pColor);
        agl::record::FreeTexture(pDepth);
        m_Sampler.Show(GetResult());
        ApplyPlainState();
        m_Width = ConvertToU32Saturated(m_Target.reduction[0] * static_cast<f32>(m_Width));
        m_Height = ConvertToU32Saturated(m_Target.reduction[1] * static_cast<f32>(m_Height));
        if (m_Target.reduction[0] * m_Target.reduction[1] < 1.0f) Reduce();
        Blur(*program.pVariations->pDefault);
        m_Sampler.Show(GetResult());
    }

private:
    u32 CalcSize(f32 size) const {
        constexpr u32 kMultipleOf8 = ~7u;
        const u32 result = ConvertToU32Saturated(size);
        return (m_Target.sizeFlags & ReflectionTarget::Flag_MultipleOf8) != 0 ? result & kMultipleOf8 : result;
    }

    void MakeValues() {
        agl::DepthGridView& view = m_Values.view;
        view.unk03c = 1.0f;
        view.unk1f0 = 0.5625f;
        view.Set(m_Record.frustum);
    }

    void* Allocate(const char* pName, u32 format, TexturePlace place) {
        agl::DynamicTextureDesc desc;
        desc.pName = pName;
        desc.format = format;
        desc.width = m_Width;
        desc.height = m_Height;
        return &agl::record::AllocateTexture(m_Holder, desc, place);
    }

    const agl::record::ShownTexture& GetResult() const {
        return agl::record::GetShown(*static_cast<const agl::DynamicTexture*>(m_Record.pTexture));
    }
    void SetResult(void* pTexture) {
        agl::record::FreeTexture(m_Record.pTexture);
        m_Record.pTexture = pTexture;
    }

    agl::Viewport MakeViewport() const {
        agl::Viewport viewport;
        viewport.vtable = reinterpret_cast<u64>(engine::GetAddresses().pViewportVtable) + agl::kVirtualTableHeader;
        viewport.bounds = agl::CalcViewportBounds(m_Buffer.buffer.GetVirtualWidth(), m_Buffer.buffer.GetVirtualHeight(),
                                                  *static_cast<const s32*>(engine::GetAddresses().pViewportMode));
        return viewport;
    }

    void ApplyPlainState() {
        agl::DrawState state;
        agl::record::Initialize(state);
        state.depthTest = 0;
        state.depthWrite = 0;
        state.flags &= ~1u;
        agl::record::Apply(m_Holder, state);
    }

    void End() {
        agl::record::PopTarget(m_Holder);
        agl::record::Barrier(m_Holder, m_Buffer.buffer, kBarrier);
    }

    void DrawModels() {
        constexpr s32 kInvokeSlot = 0;
        constexpr s32 kIsNoDummySlot = 2;
        m_Buffer.SetSize(agl::record::GetSize(m_Color.Get()));
        m_Buffer.buffer.SetVirtualSize(m_ViewBuffer.GetVirtualWidth(), m_ViewBuffer.GetVirtualHeight());
        m_Buffer.viewport = MakeViewport();
        agl::RenderBufferClearValues clear;
        for (auto& color : clear.colors) {
            for (s32 i = 0; i < 3; i++) color[i] = m_Target.clearColor[i];
        }
        clear.depth = 1.0f;
        agl::record::SetUpTargets(m_Holder, m_Buffer.buffer, m_Buffer.viewport, kColorAndDepth, kColorAndDepth, clear);
        agl::record::SetViewport(m_Holder, m_Buffer.viewport, m_Buffer.buffer);
        const engine::Calls& calls = engine::GetCalls();
        const void* pCallback = &m_Target.pVirtuals;
        if ((calls.delegate_is_bound(engine::GetVirtual(pCallback, kIsNoDummySlot), pCallback) & 1u) != 0) {
            ModelsArgument argument;
            argument.viewSlot = m_ViewSlot;
            argument.pHolder = &m_Holder;
            calls.delegate_invoke(engine::GetVirtual(pCallback, kInvokeSlot), pCallback, &argument);
        }
        End();
    }

    /// agl's program of the pass: a variation for some formats
    const agl::ShaderProgram& GetProgram() const {
        struct Programs {
            struct List {
                u8 unk000[0x520] = {};
                const agl::ShaderProgram* pReflection = nullptr;   // +0x520
            };
            u8 unk00[0x10] = {};
            const List* pList = nullptr;   // +0x10
        };
        constexpr s32 kFormatWithAlpha = 3;   // (index 1 and 3; the meaning is a guess)
        const agl::ShaderProgramVariations& variations = *GetObject<Programs>(engine::GetAddresses().pAglPrograms).pList->pReflection->pVariations;
        const bool isOther = (m_Target.formatIndex | 2) == kFormatWithAlpha;
        return variations.pPrograms[isOther && variations.count > 1 ? 1 : 0];
    }

    void DrawQuad(const agl::ShaderProgram& program) {
        const agl::UniformBlock& block = agl::GetUniformRing().Allocate(&m_Values, sizeof(m_Values));
        agl::record::ResolveProgram(program.state.lock, program);
        agl::record::BindBlock(m_Holder, block, program.GetUniformBlockLocation(0), 0);
        const auto& arrays = GetObject<agl::PrimitiveShapeVertexArrays>(engine::GetAddresses().pPrimitiveVertexArrays);
        const auto& meshes = GetObject<agl::PrimitiveShapeMeshes>(engine::GetAddresses().pPrimitiveMeshes);
        const auto& indices = reinterpret_cast<const agl::IndexStream&>(meshes.screenQuad);
        agl::record::BindVertexStates(m_Holder, arrays.screenQuad);
        agl::record::BindVertexBuffers(m_Holder, arrays.screenQuad);
        agl::record::DrawIndices(m_Holder, indices, indices.primitive, 1);
    }

    /// The models' picture into one of the result's format; what is far away disappears
    const agl::ShaderProgram& DrawFaded(void* pColor, void* pDepth) {
        m_Sampler.Show(agl::record::GetShown(*static_cast<const agl::DynamicTexture*>(pColor)));
        agl::record::FreeTexture(m_Record.pTexture);
        m_Record.pTexture = Allocate("reflection buffer", m_Format, TexturePlace::ReflectionBuffer);
        m_Color.SetTexture(m_Record.pTexture);
        agl::record::SetUpTargets(m_Holder, m_Buffer.buffer, m_Buffer.viewport, 0, 0, agl::RenderBufferClearValues{});
        agl::record::SetViewport(m_Holder, m_Buffer.viewport, m_Buffer.buffer);

        const f32 range = m_Target.fadeEnd - m_Target.fadeStart;
        m_Values.fade[1] = range != 0.0f ? 1.0f / range : 1.0f;
        m_Values.fade[0] = m_Target.fadeEnd * m_Values.fade[1];
        m_Values.texel[0] = 1.0f / static_cast<f32>(m_Width);
        m_Values.texel[1] = 1.0f / static_cast<f32>(m_Height);
        ApplyPlainState();
        const agl::ShaderProgram& program = GetProgram();
        {
            agl::record::Sampler depth(true);
            GetData(depth).Show(agl::record::GetShown(*static_cast<const agl::DynamicTexture*>(pDepth)));
            constexpr u8 kLinear = 1;
            constexpr u8 kNoMip = 0;
            reinterpret_cast<ShadowTextureSampler&>(depth.Get()).SetFilter(kLinear, kLinear, kNoMip);
            agl::record::BindProgram(m_Holder, program);
            BindResult(program);
            depth.Bind(m_Holder, program, 1);
            DrawQuad(program);
        }
        End();
        return program;
    }

    void BindResult(const agl::ShaderProgram& program) {
        agl::record::BindTexture(m_Holder, program, 0, reinterpret_cast<agl::TextureSampler&>(m_Sampler));
    }

    void Reduce() {
        void* pReduced = Allocate("reflection_reduce", m_Format, TexturePlace::ReflectionReduce);
        m_Color.SetTexture(pReduced);
        m_Buffer.SetSize(agl::record::GetSize(m_Color.Get()));
        m_Buffer.buffer.SetRenderTargetDepth(nullptr);
        agl::record::BeginTargets(m_Holder, m_Buffer.buffer, 1);
        agl::record::SetViewport(m_Holder, m_Buffer.viewport, m_Buffer.buffer);
        agl::record::TextureDraw draw;
        draw.pSampler = &m_Sampler;
        draw.pViewport = &m_Buffer.viewport;
        draw.pScale = m_Target.reduction;
        draw.pPosition = static_cast<const f32*>(engine::GetAddresses().pBlitUnkB);   // 0, 0
        agl::record::CopyTexture(m_Holder, draw);
        End();
        SetResult(pReduced);
    }

    void Blur(const agl::ShaderProgram& program) {
        agl::record::BindProgram(m_Holder, program);
        const f32 texelX = 1.0f / static_cast<f32>(m_Width);
        const f32 texelY = 1.0f / static_cast<f32>(m_Height);
        for (s32 i = 0; i < m_Target.blurCount; i++) {
            void* pBlurred = Allocate("reflection_color_blur", m_Format, TexturePlace::ReflectionBlur);
            m_Color.SetTexture(pBlurred);
            const agl::Viewport viewport = MakeViewport();
            agl::record::BeginTargets(m_Holder, m_Buffer.buffer, 1);
            agl::record::SetViewport(m_Holder, viewport, m_Buffer.buffer);
            m_Sampler.Show(GetResult());
            BindResult(program);
            const bool isX = i % 2 != 0 ? m_Target.blurAxes != ReflectionTarget::BlurAxes_AlternateFrom
                                        : m_Target.blurAxes >= ReflectionTarget::BlurAxes_AlternateFrom;
            m_Values.texel[0] = isX ? texelX * m_Target.blurWidth[0] : 0.0f;
            m_Values.texel[1] = isX ? 0.0f : texelY * m_Target.blurWidth[1];
            DrawQuad(program);
            End();
            SetResult(pBlurred);
        }
    }

    Reflection& m_Target;
    agl::DrawHolder& m_Holder;
    u32 m_ViewSlot = 0;
    const agl::RenderBuffer& m_ViewBuffer;
    ReflectionRecord& m_Record;
    agl::TextureSamplerData& m_Sampler;
    u32 m_Format = 0;
    u32 m_Width = 0;
    u32 m_Height = 0;
    Values m_Values;
    agl::record::LocalColorTarget m_Color;
    agl::record::LocalDepthTarget m_Depth;
    agl::record::LocalBuffer m_Buffer;
};

}  // namespace

ReflectionChannels Reflection::GetChannels() const {
    ReflectionChannels channels;
    channels.colors[0] = static_cast<u8>(GetReflectionTargetFormat(*this));
    channels.depth = kDepthFormat;
    return channels;
}

void Reflection::Draw(agl::DrawHolder& holder, u32 viewSlot, const agl::RenderBuffer& viewBuffer) {
    Renderer(*this, holder, viewSlot, viewBuffer).Draw();
}

}  // namespace gsys
