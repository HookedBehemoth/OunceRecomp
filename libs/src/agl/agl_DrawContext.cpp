#include "agl/agl_DrawContext.h"

#include <algorithm>

#include "nn/util/util_Memory.h"

namespace agl::detail {
// (the host's memory is coherent)
__attribute__((weak)) void FlushMappedRange(MemoryPool*, s64, s64) {}
__attribute__((weak)) void InvalidateMappedRange(MemoryPool*, s64, s64) {}
}  // namespace agl::detail

namespace agl {

namespace {

constexpr char kEmptyString[] = "";

bool NamesEqual(const char* a, const char* b) {
    if (a == b) return true;
    u64 left = 0x400001;
    for (;;) {
        const u8 ca = static_cast<u8>(*a++);
        const u8 cb = static_cast<u8>(*b++);
        if (ca != cb) return false;
        if (ca == 0) return true;
        if (--left == 0) return false;
    }
}

}  // namespace

bool DrawContext::SetGeometryMode(const ShapeResource& shape) {
    const u8 mode = shape.geometryMode;
    const u8 last = geometryMode;
    if (mode != last) {
        geometryMode = mode;
        const u32 f = flags;
        if (mode == GeometryMode::kMode1 || (f & ContextFlag::kGeometryMode1) != 0) {
            flags = (f & ~ContextFlag::kGeometryMode1) |
                    (mode == GeometryMode::kMode1 ? ContextFlag::kGeometryMode1 : 0u);
        }
    }
    return mode != last;
}

bool SetGeometryMode(DrawContext& ctx, const ShapeResource& shape) {
    return ctx.SetGeometryMode(shape);
}

nn::gfx::ShaderStage ToGfxShaderStage(nvn::ShaderStage stage) {
    switch (stage) {
        case nvn::ShaderStage::Vertex:
            return nn::gfx::ShaderStage_Vertex;
        case nvn::ShaderStage::Fragment:
            return nn::gfx::ShaderStage_Pixel;
        case nvn::ShaderStage::Geometry:
            return nn::gfx::ShaderStage_Geometry;
        case nvn::ShaderStage::Compute:
            return nn::gfx::ShaderStage_Compute;
        case nvn::ShaderStage::Task:
            return static_cast<nn::gfx::ShaderStage>(7);
        case nvn::ShaderStage::Mesh:
            return static_cast<nn::gfx::ShaderStage>(8);
        case nvn::ShaderStage::Stage8:
            return static_cast<nn::gfx::ShaderStage>(6);
        case nvn::ShaderStage::TessControl:
            return nn::gfx::ShaderStage_Hull;
        case nvn::ShaderStage::TessEvaluation:
            return nn::gfx::ShaderStage_Domain;
    }
    return nn::gfx::ShaderStage_Vertex;
}





bool UniformBlock::Bind(nn::gfx::CommandBuffer* pCmd, u32 location, s32 element) const {
    const u8 copies = m_Copies;
    const u64 base = m_BaseAddress;
    const u16 elements = m_ElementCount;
    const u32 size = m_Size;

    const u32 alignFirst = GetAlignment();
    const u32 padded = size + alignFirst - 1u;
    const u32 alignment = GetAlignment();

    if (location == LocationWord::kNone) return false;

    const u32 member = padded & (0u - alignment);
    const u32 index32 =
        static_cast<u32>(elements) * static_cast<u32>(copies >> kCurrentCopyShift) + static_cast<u32>(element);
    const s64 index = static_cast<s64>(static_cast<s32>(index32));
    const u64 address = static_cast<u64>(member) * static_cast<u64>(index) + base;
    const usize boundSize = static_cast<usize>(m_Size);

    const s32 slot0 = static_cast<s8>(static_cast<u8>(location));
    const s32 slot1 = static_cast<s8>(static_cast<u8>(location >> LocationWord::kSlot1Shift));
    const s32 slot2 = static_cast<s8>(static_cast<u8>(location >> LocationWord::kSlot2Shift));
    const bool b0Set = (location & LocationWord::kNoSlot) != LocationWord::kNoSlot;
    const bool b1Set = ((location >> LocationWord::kSlot1Shift) & LocationWord::kNoSlot) != LocationWord::kNoSlot;
    const bool fragment = (location >> LocationWord::kModeHighShift) >= LocationWord::kModeHigh &&
                          ((location >> LocationWord::kSlot2Shift) & LocationWord::kNoSlot) != LocationWord::kNoSlot;
    const auto mode = static_cast<LocationMode>(location >> LocationWord::kModeShift);

    if (mode == LocationMode::kGraphics) {
        if (b0Set) BindStage(pCmd, nvn::ShaderStage::Vertex, slot0, address, boundSize);
        if (fragment) BindStage(pCmd, nvn::ShaderStage::Fragment, slot2, address, boundSize);
        if (b1Set) BindStage(pCmd, nvn::ShaderStage::Geometry, slot1, address, boundSize);
        return true;
    }
    if (mode == LocationMode::kMesh) {
        if (fragment) BindStage(pCmd, nvn::ShaderStage::Fragment, slot2, address, boundSize);
        if (b0Set) BindStage(pCmd, nvn::ShaderStage::Task, slot0, address, boundSize);
        if (b1Set) BindStage(pCmd, nvn::ShaderStage::Mesh, slot1, address, boundSize);
        return true;
    }
    if (mode == LocationMode::kAllStages) {
        if (!b0Set) return true;
        BindStage(pCmd, nvn::ShaderStage::Vertex, slot0, address, boundSize);
        BindStage(pCmd, nvn::ShaderStage::Fragment, slot0, address, boundSize);
        BindStage(pCmd, nvn::ShaderStage::Geometry, slot0, address, boundSize);
        BindStage(pCmd, nvn::ShaderStage::Compute, slot0, address, boundSize);
        BindStage(pCmd, nvn::ShaderStage::Task, slot0, address, boundSize);
        BindStage(pCmd, nvn::ShaderStage::Mesh, slot0, address, boundSize);
        return true;
    }
    if (fragment) BindStage(pCmd, nvn::ShaderStage::Fragment, slot2, address, boundSize);
    if (mode == LocationMode::kCompute) {
        if (b0Set) BindStage(pCmd, nvn::ShaderStage::Compute, slot0, address, boundSize);
    } else if (mode == LocationMode::kStage8) {
        if (b0Set) BindStage(pCmd, nvn::ShaderStage::Stage8, slot0, address, boundSize);
    }
    return true;
}

bool BindTextureLocation(nn::gfx::CommandBuffer* pCmd, u32 location, const nn::gfx::DescriptorSlot& textureSlot,
                         const nn::gfx::DescriptorSlot& samplerSlot) {
    if (!pCmd || location == LocationWord::kNone) return false;

    const s32 slot0 = static_cast<s8>(static_cast<u8>(location));
    const s32 slot1 = static_cast<s8>(static_cast<u8>(location >> LocationWord::kSlot1Shift));
    const s32 slot2 = static_cast<s8>(static_cast<u8>(location >> LocationWord::kSlot2Shift));
    const bool b0Set = (location & LocationWord::kNoSlot) != LocationWord::kNoSlot;
    const bool b1Set = ((location >> LocationWord::kSlot1Shift) & LocationWord::kNoSlot) != LocationWord::kNoSlot;
    const bool fragment = (location >> LocationWord::kModeHighShift) >= LocationWord::kModeHigh &&
                          ((location >> LocationWord::kSlot2Shift) & LocationWord::kNoSlot) != LocationWord::kNoSlot;
    const auto mode = static_cast<LocationMode>(location >> LocationWord::kModeShift);

    auto bind = [&](nvn::ShaderStage stage, s32 slot) {
        pCmd->SetTextureAndSampler(slot, ToGfxShaderStage(stage), textureSlot, samplerSlot);
    };

    if (mode == LocationMode::kGraphics) {
        if (b0Set) bind(nvn::ShaderStage::Vertex, slot0);
        if (fragment) bind(nvn::ShaderStage::Fragment, slot2);
        if (b1Set) bind(nvn::ShaderStage::Geometry, slot1);
        return true;
    }
    if (mode == LocationMode::kMesh) {
        if (fragment) bind(nvn::ShaderStage::Fragment, slot2);
        if (b0Set) bind(nvn::ShaderStage::Task, slot0);
        if (b1Set) bind(nvn::ShaderStage::Mesh, slot1);
        return true;
    }
    if (mode == LocationMode::kAllStages) {
        if (!b0Set) return true;
        bind(nvn::ShaderStage::Vertex, slot0);
        bind(nvn::ShaderStage::Fragment, slot0);
        bind(nvn::ShaderStage::Geometry, slot0);
        bind(nvn::ShaderStage::Compute, slot0);
        bind(nvn::ShaderStage::Task, slot0);
        bind(nvn::ShaderStage::Mesh, slot0);
        return true;
    }
    if (fragment) bind(nvn::ShaderStage::Fragment, slot2);
    if (mode == LocationMode::kCompute) {
        if (b0Set) bind(nvn::ShaderStage::Compute, slot0);
    } else if (mode == LocationMode::kStage8) {
        if (b0Set) bind(nvn::ShaderStage::Stage8, slot0);
    }
    return true;
}

bool TexResMgr::IsNameResolverEnabled() const {
    return false;
}

void TexResMgr::ResolveName(sead::BufferedSafeString& name, const char** ppFileName, const char** ppTextureName,
                            const ResFileTex* pFile) {
    if (ppTextureName && *ppTextureName && name.cstr() != *ppTextureName) name.copy(*ppTextureName);
}

TexData* TexResMgr::RequestTexture(const TexRequest& req, u32 flags) {
    return nullptr;
}

void TexResMgr::FindHandle(TexHandle& out, const TexNameKey& key) {
    out = TexHandle{};
}

void TexResMgr::ReleaseTexture(const TexNameKey& key, u64 arg28) {}

void TexResMgr::ReleaseHandle(TexHandle& handle) {
    handle = TexHandle{};
}

u32 TexResMgr::BindMaterialAnimTexture(const ResMaterialAnim* pAnim, s32 index, const ResFileTex* pFile, u64 arg28,
                                       u8 secondRequest, u64 arg40, u64 dummyOwner) {
    BindTexturesArg arg;
    arg.pFile = const_cast<ResFileTex*>(pFile);
    arg.arg28 = arg28;
    arg.secondRequest = secondRequest & 1u;
    arg.arg40 = arg40;
    arg.dummyOwner = dummyOwner;
    return BindNamedTexture(arg, *pAnim->ppTextureNames[index], &pAnim->ppViews[index], &pAnim->pSlots[index]);
}

bool TexResMgr::BindNamedTexture(const BindTexturesArg& arg, const ResString& textureName, const nn::gfx::TextureView** ppView,
                                 nn::gfx::DescriptorSlot* pSlot) {
    sead::FixedSafeString<0x7e> name;
    const char* pFileName = arg.pFile->pName->text;
    const char* pTextureName = textureName.text;
    if (IsNameResolverEnabled()) {
        ResolveName(name, &pFileName, &pTextureName, arg.pFile);
    } else {
        name.copy(pTextureName);
    }
    name.getBuffer()[name.getBufferSize() - 1] = '\0';
    pPath[pathCap - 1] = '\0';

    TexRequest request;
    request.pPrefix = pPath;
    request.pName = name.cstr();
    request.arg28 = arg.arg28;
    request.dummyOwner = arg.dummyOwner;
    const TexData* pTexture = RequestTexture(request, 1);
    if (pTexture == nullptr) return false;

    TexNameKey key;
    key.hash = CalcTextureNameHash(name.cstr());
    key.pName = name.cstr();
    TexHandle handle;
    FindHandle(handle, key);
    if (arg.secondRequest) {
        request.pPrefix = kEmptyString;
        request.second = 1;
        request.arg40 = arg.arg40;
        RequestTexture(request, 1);
    }
    *ppView = pTexture->pView;
    *pSlot = pTexture->slot;
    ReleaseHandle(handle);
    return true;
}

bool TexResMgr::BindMaterialTexture(const BindTexturesArg& arg, ResMaterialTex& material, u32 index) {
    return BindNamedTexture(arg, *material.ppTextureNames[index], &material.ppViews[index], &material.pSlots[index]);
}

bool TexResMgr::BindMaterialTextures(const BindTexturesArg& arg, s32& bound) {
    for (u32 m = 0; m < arg.pFile->modelCount; ++m) {
        ResModelTex& model = arg.pFile->pModels[m];
        for (u32 i = 0; i < model.materialCount; ++i) {
            ResMaterialTex& material = model.pMaterials[i];
            for (u32 t = 0; t < material.textureCount; ++t) {
                if (!BindMaterialTexture(arg, material, t)) return false;
                ++bound;
            }
        }
    }
    return true;
}

bool TexResMgr::BindAnimTexture(const BindTexturesArg& arg, const ResMaterialAnim& anim, s32 texture, s32& bound) {
    const u32 result = BindMaterialAnimTexture(&anim, texture, arg.pFile, arg.arg28, arg.secondRequest, arg.arg40,
                                               arg.dummyOwner);
    if (!(result & 1u)) return false;
    ++bound;
    return true;
}

/// The textures an animation shows at a frame, each once
s32 ResMaterialAnim::CollectTextures(s32 (&textures)[ResMaterialAnim::kMaxUnique], f32 frame) const {
    s32 count = 0;
    for (u32 m = 0; m < perMaterialCount; ++m) {
        const ResPerMaterialAnim& material = pPerMaterial[m];
        for (u32 p = 0; p < material.patternCount; ++p) {
            const ResPatternInfo& info = material.pPatternInfos[p];
            s32 texture;
            if (info.curveIndex == ResPatternInfo::kConstant) {
                texture = material.pConstants[info.constantIndex].value;
            } else {
                CurveCache cache{};
                cache.start = CurveCache::NoFrame;
                texture = material.pCurves[info.curveIndex].EvalInt(cache, frame);
            }
            if (texture == -1 || count == ResMaterialAnim::kMaxUnique) continue;
            if (std::find(textures, textures + count, texture) == textures + count) textures[count++] = texture;
        }
    }
    return count;
}

bool TexResMgr::BindListedAnimTextures(const BindTexturesArg& arg, const ResMaterialAnim& anim, s32& bound) {
    bool ok = true;
    for (s32 i = 0; i < arg.animCount; ++i) {
        if (!NamesEqual(anim.pName->text, arg.ppAnimNames[i])) continue;
        s32 textures[ResMaterialAnim::kMaxUnique];
        const s32 count = anim.CollectTextures(textures, arg.pAnimFrames[i]);
        for (s32 t = 0; t < count && ok; ++t) ok = BindAnimTexture(arg, anim, textures[t], bound);
    }
    return ok;
}

bool TexResMgr::BindAnimTextures(const BindTexturesArg& arg, s32& bound) {
    for (u32 i = 0; i < arg.pFile->materialAnimCount; ++i) {
        const ResMaterialAnim& anim = arg.pFile->pMaterialAnims[i];
        bool listed = false;
        for (s32 n = 0; n < arg.animCount && !listed; ++n) listed = NamesEqual(anim.pName->text, arg.ppAnimNames[n]);
        if (arg.listedOnly) {
            if (listed && !BindListedAnimTextures(arg, anim, bound)) return false;
        } else if (!listed) {
            for (u32 t = 0; t < anim.textureCount; ++t) {
                if (!BindAnimTexture(arg, anim, static_cast<s32>(t), bound)) return false;
            }
        }
    }
    return true;
}

u32 TexResMgr::BindResTextures(const BindTexturesArg& arg) {
    s32 bound = 0;
    const bool ok = (arg.bindMaterials != 1 || BindMaterialTextures(arg, bound)) &&
                    (arg.bindAnims != 1 || BindAnimTextures(arg, bound));
    if (!ok) Rollback(arg, bound);
    return ok;
}

u32 BindResTextures(TexResMgr& mgr, const BindTexturesArg& arg) {
    return mgr.BindResTextures(arg);
}

}  // namespace agl
