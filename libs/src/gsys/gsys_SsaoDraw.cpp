#include "gsys/gsys_Ssao.h"

#include "agl/agl_RecordSampler.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_UniformRing.h"
#include "engine/engine_Calls.h"
#include "nvn/nvn_Procs.h"

namespace gsys {

namespace {

constexpr u32 kFormat_Occlusion = 1;
constexpr u32 kFormat_WithDepth = 0x19;
constexpr u32 kFormat_Depth = 0x14;
constexpr u32 kTextureOption = 2;
constexpr u8 kNearest = 0;
constexpr u8 kLinear = 1;
constexpr u8 kMip_None = 0;
constexpr u8 kMip_Nearest = 1;
constexpr u8 kMip_Linear = 2;
constexpr u32 kDirty_Filter = 1u << 2;
constexpr u32 kDirty_Lod = 1u << 3;

const agl::DynamicTexture& AsTexture(const void* pTexture) { return *static_cast<const agl::DynamicTexture*>(pTexture); }

agl::DynamicTextureDesc MakeDesc(const char* pName, u32 format, u32 width, u32 height) {
    agl::DynamicTextureDesc desc;
    desc.pName = pName;
    desc.format = format;
    desc.width = width;
    desc.height = height;
    desc.unk30 = kTextureOption;
    return desc;
}

void SetFilter(agl::TextureSamplerData& sampler, u8 filter, u8 mipFilter) {
    sampler.desc.magFilter = sampler.desc.minFilter = filter;
    sampler.desc.mipFilter = mipFilter;
    sampler.dirty |= kDirty_Filter;
}

void SetLods(agl::TextureSamplerData& sampler, f32 maxLod) {
    sampler.desc.minLod = 0.0f;
    sampler.desc.maxLod = maxLod;
    sampler.desc.lodBias = 0.0f;
    sampler.dirty |= kDirty_Lod;
}

}  // namespace

void Ssao::AllocateTexture(agl::DrawHolder& holder, u32 width, u32 height, u32 viewIndex) {
    if (isOn != 1) return;
    SsaoView& view = GetView(viewIndex);
    const bool twoLevels = hasLevels.ref() != 0;
    agl::DynamicTextureDesc desc = MakeDesc("ssao", kFormat_Occlusion, width, height);
    desc.mipLevels = twoLevels ? 2 : 1;
    agl::DynamicTexture& texture = agl::record::AllocateTexture(holder, desc, engine::TexturePlace::Ssao);
    view.pTexture = &texture;
    view.sampler.Show(texture);
    SetFilter(view.sampler, kLinear, twoLevels ? kMip_Nearest : kMip_None);
    SetLods(view.sampler, twoLevels ? 2.0f : 1.0f);
}

void Ssao::AllocateWork(agl::DrawHolder& holder, u32 width, u32 height, u32 viewIndex) {
    if (isOn != 1) return;
    SsaoView& view = GetView(viewIndex);
    const bool keepsDepth = blurKind.ref() == BlurKind_Bell && unk1f0.ref() >= 1 && unk1f0.ref() <= 2;
    const agl::DynamicTextureDesc desc = MakeDesc("ssao_work", keepsDepth ? kFormat_WithDepth : kFormat_Occlusion, width, height);
    view.pWorkA = &agl::record::AllocateTexture(holder, desc, engine::TexturePlace::SsaoWorkA);
    view.pWorkB = &agl::record::AllocateTexture(holder, desc, engine::TexturePlace::SsaoWorkB);
    if (!hasDepthLevels.ref()) return;
    agl::DynamicTextureDesc depthDesc = MakeDesc("ssao_work_depth", kFormat_Depth, width, height);
    depthDesc.mipLevels = unk370.ref();
    view.pWorkDepth = &agl::record::AllocateTexture(holder, depthDesc, engine::TexturePlace::SsaoWorkDepth);
}

/// The chain's dispatches for a view
class Ssao::Recorder {
public:
    Recorder(const Ssao& ssao, SsaoView& view, agl::DrawHolder& holder) : m_Ssao(ssao), m_View(view), m_Holder(holder) {
        const agl::DynamicTexture& texture = AsTexture(view.pTexture);
        m_Width = texture.GetWidth();
        m_Height = texture.GetHeight();
        const f32 size[4] = {static_cast<f32>(m_Width), static_cast<f32>(m_Height), 1.0f / static_cast<f32>(m_Width),
                             1.0f / static_cast<f32>(m_Height)};
        m_pSizeBlock = &agl::GetUniformRing().Allocate(size, sizeof size);
    }

    void MakeDepthLevels(const agl::RegisteredTextureData& depth) {
        constexpr u32 kReduce_Lowest = 2;   // (meaning a guess)
        Read(depth, kNearest, kMip_Nearest);
        Write(m_View.pWorkDepth);
        Dispatch(*m_Ssao.pCopyProgram->pVariations->pDefault, nullptr, 16, 16);
        WaitForWrite();
        const u32 option[2] = {kReduce_Lowest, 0};
        engine::GetCalls().texture_levels_make(m_View.pWorkDepth, &m_Holder, option);
        m_View.input.Show(AsTexture(m_View.pWorkDepth));
        SetFilter(m_View.input, kLinear, kMip_Linear);
        SetLods(m_View.input, static_cast<f32>(static_cast<s32>(m_Ssao.unk370.ref()) - 1));
    }
    void Search() {
        const agl::ShaderProgramVariations& variations = *m_Ssao.pDetectProgram->pVariations;
        u32 variation = variations.GetOptionStride(2);
        if (m_Ssao.hasDepthLevels.ref()) variation += variations.GetOptionStride(0);
        if (m_Ssao.unk3b0.ref()) variation += variations.GetOptionStride(1);
        Write(m_View.pWorkA);
        Dispatch(*variations.GetVariation(variation), &m_View.detectBlock, 16, 32);
        WaitForWrite();
    }
    void Blur() {
        switch (m_Ssao.blurKind.ref()) {
            case BlurKind_Repeat: m_Ssao.repeatCount.ref() > 0 ? BlurRepeatedly() : CopyResult(); break;
            case BlurKind_Bell: BlurBell(); break;
            default: break;
        }
    }

    void Read(const agl::RegisteredTextureData& texture, u8 filter, u8 mipFilter) {
        m_View.input.Show(texture);
        SetFilter(m_View.input, filter, mipFilter);
    }

private:
    void Write(const void* pTexture) { m_View.output.Show(AsTexture(pTexture), m_View.output.level, m_View.output.layer); }
    void WaitForWrite() {
        agl::record::Barrier(m_Holder, reinterpret_cast<const agl::record::BarrierTarget&>(m_View.output), {1});
    }
    void BindBlock(const agl::ShaderProgram& program, const agl::UniformBlock& block, u32 slot) {
        agl::record::ResolveProgram(program.state.lock, program);
        agl::record::BindBlock(m_Holder, block, program.GetUniformBlockLocation(slot), 0);
    }
    /// (pBlock null: the program has the size only)
    void Dispatch(const agl::ShaderProgram& program, const agl::UniformBlock* pBlock, u32 groupWidth, u32 groupHeight) {
        agl::record::BindProgram(m_Holder, program);
        if (pBlock != nullptr) BindBlock(program, *pBlock, 0);
        BindBlock(program, *m_pSizeBlock, pBlock != nullptr ? 1 : 0);
        agl::record::BindTexture(m_Holder, program, 0, reinterpret_cast<agl::TextureSampler&>(m_View.input));
        agl::record::BindImage(m_Holder, program, m_View.output);
        nvn::GetProcs().CommandBufferDispatchCompute(m_Holder.pCommands, static_cast<s32>((m_Width + groupWidth - 1) / groupWidth),
                                                     static_cast<s32>((m_Height + groupHeight - 1) / groupHeight), 1);
    }
    void BlurRepeatedly() {
        const agl::ShaderProgramVariations& variations = *m_Ssao.pRepeatProgram->pVariations;
        const s32 count = m_Ssao.repeatCount.ref();
        for (s32 i = 0; i < count; ++i) {
            const bool isLast = i == count - 1;
            Read(AsTexture(m_View.pWorkA), kLinear, kMip_Nearest);
            Write(m_View.pWorkB);
            Dispatch(*variations.pDefault, nullptr, 8, 16);
            WaitForWrite();
            m_View.input.Show(AsTexture(m_View.pWorkB));
            Write(isLast ? m_View.pTexture : m_View.pWorkA);
            Dispatch(variations.pPrograms[0], nullptr, 16, 8);
            if (!isLast) WaitForWrite();
        }
    }
    void CopyResult() {
        Read(AsTexture(m_View.pWorkA), kNearest, kMip_Nearest);
        Write(m_View.pTexture);
        Dispatch(m_Ssao.pCopyProgram->pVariations->pPrograms[0], nullptr, 16, 16);
    }
    void BlurBell() {
        const agl::ShaderProgramVariations& variations = *m_Ssao.pBlurProgram->pVariations;
        Read(AsTexture(m_View.pWorkA), kNearest, kMip_Nearest);
        Write(m_View.pWorkB);
        Dispatch(*variations.pDefault, &m_Ssao.blurBlock, 8, 16);
        WaitForWrite();
        m_View.input.Show(AsTexture(m_View.pWorkB));
        Write(m_View.pTexture);
        Dispatch(variations.pPrograms[0], &m_Ssao.blurBlock, 16, 8);
    }

    const Ssao& m_Ssao;
    SsaoView& m_View;
    agl::DrawHolder& m_Holder;
    const agl::UniformBlock* m_pSizeBlock = nullptr;
    u32 m_Width = 0;
    u32 m_Height = 0;
};

void Ssao::Dispatch(agl::DrawHolder& holder, const agl::RegisteredTextureData& depth, u32 viewIndex) {
    if (isOn != 1) return;
    Recorder recorder(*this, GetView(viewIndex), holder);
    if (hasDepthLevels.ref()) {
        recorder.MakeDepthLevels(depth);
    } else {
        recorder.Read(depth, kLinear, kMip_None);
    }
    recorder.Search();
    recorder.Blur();
}

}  // namespace gsys
