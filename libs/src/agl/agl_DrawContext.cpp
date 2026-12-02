#include "agl/agl_DrawContext.h"

#include "nn/util/util_Memory.h"

namespace agl {

namespace {

constexpr char kEmptyString[] = "";
constexpr s32 kNameCap = 0x7e;
constexpr s32 kMaxUnique = 0x44;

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

void CopyName(NameBuffer& buf, const char* pSrc) {
    char* pDst = buf.pPtr;
    s32 len = 0;
    if (pSrc != nullptr && pSrc[0] != 0) {
        u64 i = 0;
        for (;;) {
            if (i == 0x400000) {
                len = 0;
                break;
            }
            const u8 c = static_cast<u8>(pSrc[1 + i]);
            ++i;
            if (c == 0) {
                len = static_cast<s32>(i);
                break;
            }
        }
    }
    const s32 cut = buf.cap - 1;
    const s32 n = len < cut ? len : cut;
    if (n > 0) {
        nn::util::CopyMemory(pDst, pSrc, static_cast<usize>(n));
    }
    pDst[static_cast<s64>(n)] = 0;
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

void UniformBlock::BindStage(nn::gfx::CommandBuffer* pCmd, nvn::ShaderStage stage, s32 slot, u64 address, usize size) const {
    if (!pCmd) return;
    pCmd->SetConstantBuffer(slot, ToGfxShaderStage(stage), nn::gfx::GpuAddress(address), size);
}

void ShaderStorageBlock::BindStage(nn::gfx::CommandBuffer* pCmd, nvn::ShaderStage stage, s32 slot, u64 address,
                                   usize size) const {
    if (!pCmd) return;
    pCmd->SetUnorderedAccessBuffer(slot, ToGfxShaderStage(stage), nn::gfx::GpuAddress(address), size);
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

s32 ResAnimCurve::EvalInt(CurveCache& cache, f32 frame) const {
    nn::util::CopyMemory(&cache.frameBits, &frame, sizeof(cache.frameBits));
    cache.valid = 1;
    return -1;
}

bool TexResMgr::IsNameResolverEnabled() const {
    return false;
}

void TexResMgr::ResolveName(NameBuffer& buf, const char** ppFileName, const char** ppTextureName,
                            const ResFileTex* pFile) {
    if (ppTextureName && *ppTextureName && buf.pPtr != *ppTextureName) {
        CopyName(buf, *ppTextureName);
    }
}

TexData* TexResMgr::RequestTexture(const TexRequest& req, u32 flags) {
    return nullptr;
}

void TexResMgr::FindHandle(TexHandle& out, const TexNameKey& key) {
    out = TexHandle{};
}

void TexResMgr::ReleaseHandle(TexHandle& handle) {
    handle = TexHandle{};
}

u32 TexResMgr::BindMaterialAnimTexture(const ResMaterialAnim* pAnim, s32 index, const ResFileTex* pFile, u64 arg28,
                                       u8 secondRequest, u64 arg40, u64 dummyOwner) {
    return 0;
}

void TexResMgr::Rollback(const BindTexturesArgHead& head, s32 bound) {}

u32 TexResMgr::BindResTextures(const BindTexturesArg& arg) {
    const ResFileTex* pFile = arg.pFile;
    const u8 secondRequest = arg.secondRequest;
    const u64 arg40 = arg.arg40;
    s32 bound = 0;
    u32 ok = 1;

    NameBuffer buf{};
    TexHandle handle{};
    RequestArea area{};
    TexNameKey key{};

    if (arg.bindMaterials == 1) {
        const u64 modelCount = pFile->modelCount;
        for (u64 mi = 0; mi != modelCount; ++mi) {
            ResModelTex* pModel = &pFile->pModels[mi];
            const u64 materialCount = pModel->materialCount;
            for (u64 ma = 0; ma != materialCount; ++ma) {
                ResMaterialTex* pMat = &pModel->pMaterials[ma];
                const u64 textureCount = pMat->textureCount;
                for (u64 k = 0; k != textureCount; ++k) {
                    const u64 dummyOwner = arg.dummyOwner;
                    buf.text[0x7d] = 0;
                    buf.text[0] = 0;
                    const u64 arg28 = arg.arg28;
                    buf.pPtr = buf.text;
                    buf.cap = kNameCap;
                    area.request.pPrefix = pFile->pName->text;
                    handle.pTextureName = pMat->ppTextureNames[k]->text;
                    if (IsNameResolverEnabled()) {
                        ResolveName(buf, &area.request.pPrefix, &handle.pTextureName, pFile);
                    } else if (buf.pPtr != handle.pTextureName) {
                        CopyName(buf, handle.pTextureName);
                    }
                    buf.pPtr[static_cast<s64>(buf.cap) - 1] = 0;
                    const char* pName = buf.pPtr;
                    key.hash = CalcTextureNameHash(pName);
                    key.pName = pName;
                    if (pPath && pathCap > 0) {
                        pPath[static_cast<s64>(pathCap) - 1] = 0;
                    }
                    area.request.arg28 = arg28;
                    area.request.second = 0;
                    area.request.pPrefix = pPath;
                    area.request.pName = pName;
                    area.request.arg40 = 0;
                    area.request.dummyOwner = dummyOwner;
                    TexData* pTd = RequestTexture(area.request, 1);
                    if (pTd == nullptr) {
                        ok = 0;
                        goto step2;
                    }
                    FindHandle(handle, key);
                    if (secondRequest != 0) {
                        area.request.arg28 = arg28;
                        area.request.pPrefix = kEmptyString;
                        area.request.pName = pName;
                        area.request.second = 1;
                        area.request.arg40 = arg40;
                        area.request.dummyOwner = dummyOwner;
                        RequestTexture(area.request, 1);
                    }
                    pMat->ppViews[k] = pTd->pView;
                    pMat->pSlots[k] = pTd->slot;
                    ReleaseHandle(handle);
                    ++bound;
                }
            }
        }
    }

step2:
    if (arg.bindAnims == 1) {
        const u16 animCount = pFile->materialAnimCount;
        if ((animCount == 0 ? 0u : ok) == 1) {
            for (u64 i = 0; i < animCount; ++i) {
                const ResMaterialAnim* pAnim = &pFile->pMaterialAnims[i];
                const u8 listedOnly = arg.listedOnly;
                const s32 listed = arg.animCount;
                bool found = false;
                u64 k = 0;
                if (listed >= 1) {
                    const char* pName = pAnim->pName->text;
                    const char* const* ppNames = arg.ppAnimNames;
                    for (k = 0;;) {
                        if (NamesEqual(pName, ppNames[k])) {
                            found = true;
                            break;
                        }
                        ++k;
                        if (k == static_cast<u32>(listed)) break;
                    }
                }
                if (!found) {
                    if (listedOnly != 0) {
                        ok = 1;
                        continue;
                    }
                    const u16 textures = pAnim->textureCount;
                    if (textures == 0) {
                        ok = 1;
                        continue;
                    }
                    for (u32 j = 0; j != textures; ++j) {
                        const u32 r = BindMaterialAnimTexture(pAnim, static_cast<s32>(j), pFile, arg.arg28,
                                                              secondRequest, arg40, arg.dummyOwner);
                        if ((r & 1u) == 0) goto fail;
                        ++bound;
                    }
                    ok = 1;
                    continue;
                }
                if (listedOnly == 0) {
                    ok = 1;
                    continue;
                }
                ok = 1;
                if (listed > static_cast<s32>(k)) {
                    for (u64 kk = static_cast<u32>(k);;) {
                        const char* pOther = arg.ppAnimNames[kk];
                        if (NamesEqual(pAnim->pName->text, pOther)) {
                            u16 perMaterial = pAnim->perMaterialCount;
                            if (perMaterial != 0) {
                                const f32 frame = arg.pAnimFrames[kk];
                                s32 unique[kMaxUnique];
                                s32 numUnique = 0;
                                for (u64 p = 0; p < perMaterial; ++p) {
                                    const ResPerMaterialAnim* pPm = &pAnim->pPerMaterial[p];
                                    if (pPm->patternCount == 0) continue;
                                    const ResPatternInfo* pInfo = pPm->pPatternInfos;
                                    for (u32 q = 0;;) {
                                        s32 v = 0;
                                        if (pInfo->curveIndex == 0xffffu) {
                                            v = pPm->pConstants[pInfo->constantIndex].value;
                                        } else {
                                            area.cache.valid = 0;
                                            area.cache.frameBits = 0x7f800000u;
                                            v = pPm->pCurves[pInfo->curveIndex].EvalInt(area.cache, frame);
                                        }
                                        if (v != -1) {
                                            bool dup = false;
                                            for (s32 u = 0; u < numUnique; ++u) {
                                                if (unique[u] == v) {
                                                    dup = true;
                                                    break;
                                                }
                                            }
                                            if (!dup && numUnique < kMaxUnique) unique[numUnique++] = v;
                                        }
                                        ++q;
                                        ++pInfo;
                                        if (q >= pPm->patternCount) break;
                                    }
                                    perMaterial = pAnim->perMaterialCount;
                                }
                                if (numUnique >= 1 && (ok & 1u) != 0) {
                                    for (s32 u = 0; u < numUnique; ++u) {
                                        const u32 r = BindMaterialAnimTexture(pAnim, unique[u], pFile, arg.arg28,
                                                                              secondRequest, arg40, arg.dummyOwner);
                                        bound += static_cast<s32>(r & 1u);
                                        ok = r;
                                        if ((r & 1u) == 0) break;
                                    }
                                }
                            }
                        }
                        ++kk;
                        if (arg.animCount <= static_cast<s32>(kk)) break;
                    }
                }
                if ((ok & 1u) == 0) break;
            }
        }
    }
    if ((ok & 1u) != 0) return 1;

fail: {
    BindTexturesArgHead head{};
    nn::util::CopyMemory(&head, &arg, sizeof(head));
    Rollback(head, bound);
    return 0;
}
}

u32 BindResTextures(TexResMgr& mgr, const BindTexturesArg& arg) {
    return mgr.BindResTextures(arg);
}

}  // namespace agl
