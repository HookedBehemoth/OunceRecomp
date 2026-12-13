#include "gsys/gsys_ModelResource.h"

#include "agl/agl_TextureData.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "gsys/gsys_RenderPipeline.h"
#include "sead/sead_Heap.h"

namespace gsys {

namespace {

// A texture the resource names given back, unless it was never bound (no view, or no slot)
void ReleaseNamedTexture(agl::TextureDataMgr& manager, const nn::gfx::TextureView* pView, nn::gfx::DescriptorSlot slot,
                         const agl::ResString& name) {
    if (pView == nullptr || !slot.IsValid()) return;
    manager.Release(agl::TexNameKey::Make(name.text), nullptr);
}

}  // namespace

// (the memory blocks' destructors, agl_memory_pool_destruct, are inlined in the game)
void ModelResource::Destruct() {
    // The memory of +0xa8 and +0xc8 is deleted with the size 1, as the game deletes it
    constexpr u64 kDeleteSize = 1;
    constexpr u64 kSkeletalAnimSize = 0x50;
    pVirtuals = engine::pModelResourceVirtuals;
    pSecondVirtuals = engine::pModelResourceSecondVirtuals;

    ModelResourceList& list = *static_cast<ModelResourceList*>(hr_pPictureSettings);
    nn::os::LockMutex(&list.mutex);
    for (ModelResource* pOther : list.resources) {
        if (pOther == this) {
            list.resources.erase(this);
            break;
        }
    }
    nn::os::UnlockMutex(&list.mutex);

    if ((flags2ac & Flag_TexturesHeld) != 0 && agl::s_pTextureDataMgr != nullptr) {
        agl::TextureDataMgr& manager = *agl::s_pTextureDataMgr;
        for (u32 m = 0; m < pResFile->modelCount; m++) {
            const agl::ResModelTex& model = pResFile->pModels[m];
            for (u32 i = 0; i < model.materialCount; i++) {
                const agl::ResMaterialTex& material = model.pMaterials[i];
                for (u32 t = 0; t < material.textureCount; t++) {
                    ReleaseNamedTexture(manager, material.ppViews[t], material.pSlots[t], *material.ppTextureNames[t]);
                }
            }
        }
        for (u32 a = 0; a < pResFile->materialAnimCount; a++) {
            const agl::ResMaterialAnim& anim = pResFile->pMaterialAnims[a];
            for (u32 t = 0; t < anim.textureCount; t++) {
                ReleaseNamedTexture(manager, anim.ppViews[t], anim.pSlots[t], *anim.ppTextureNames[t]);
            }
        }
    }

    // (the game's object there is told through its second virtual)
    if (ModelInstanceListener* pListener = GetPipelineManager().pInstanceListener) {
        reinterpret_cast<ModelResourceEndListener*>(pListener)->OnResourceEnd(this);
    }

    if (pParts != nullptr) {
        for (s32 i = partCount; i >= 1; i--) pParts[i - 1].Destruct();
        sead::FreeOnHeap(pParts, nullptr);
        pParts = nullptr;
        partCount = 0;
    }
    if (pUnk090 != nullptr) {
        sead::FreeOnHeap(pUnk090, nullptr);
        unk088 = 0;
        pUnk090 = nullptr;
    }
    for (u32 m = 0; m < pResFile->modelCount; m++) pModels[m].Destruct();
    GetBntxTextureCount(pResFile);
    if (pUnk0a8 != nullptr) agl::DeleteObject(pUnk0a8, kDeleteSize);
    if (pUnk0c8 != nullptr) agl::DeleteObject(pUnk0c8, kDeleteSize);
    for (u32 a = 0; a < pResFile->skeletalAnimCount; a++) {
        if (void* pBaked = ReleaseSkeletalAnim(pResFile->pSkeletalAnims + a * kSkeletalAnimSize)) sead::DeleteArray(pBaked);
    }
    if (pObserver != nullptr) {
        const ModelResourceEndArg arg{pResFile, this};
        pObserver->OnResourceEnd(arg);
    }
    FinalizeResFileTextures(pResFile);
    CleanupResFile(pResFile);
    nn::os::FinalizeMutex(&mutex);
    pUnk288Virtuals = engine::pModelResourceMemberVirtuals;
    pUnk280Virtuals = engine::pModelResourceMemberVirtuals;
    secondMemory.Destruct();
    memory.Destruct();
    pUnk0c0Virtuals = engine::pModelResourceBufferVirtuals;
    pUnk0a0Virtuals = engine::pModelResourceBufferVirtuals;
    pSecondVirtuals = engine::pModelResourceSecondBaseVirtuals;
}

}  // namespace gsys
