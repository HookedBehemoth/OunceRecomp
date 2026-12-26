// Texture files: relocated on their first use, their pool, their textures and views
#include "nn/gfx/gfx_ResTextureFile.h"

#include "engine/engine_Deviation.h"
#include "engine/engine_System.h"

namespace nn::gfx {

ResTextureFile* ResTextureFile::ResCast(void* pFile) {
    auto* pResFile = static_cast<ResTextureFile*>(pFile);
    if (!pResFile->fileHeader.IsRelocated()) pResFile->fileHeader.GetRelocationTable()->Relocate();
    return pResFile;
}

void ResTextureFile::Initialize(const Device* pDevice) {
    constexpr nvn::MemoryPoolFlags kPoolFlags = nvn::MemoryPoolFlags::CpuNoAccess | nvn::MemoryPoolFlags::GpuCached;
    util::BinaryBlockHeader& data = *container.pTextureData;
    const u64 size = data.GetBlockSize() - sizeof(data);
    container.pTextureMemoryPool->Init(pDevice, {util::ToUnderlying(kPoolFlags), static_cast<u32>(size), &data + 1, size},
                                         {PoolRole::Images, "nn::gfx::ResTextureFile::Initialize"});
    container.pCurrentMemoryPool = container.pTextureMemoryPool;
    container.memoryPoolOffsetBase = 0;
}

void ResTextureFile::Finalize() {
    if (container.pCurrentMemoryPool == container.pTextureMemoryPool) container.pTextureMemoryPool->Finalize();
    container.pCurrentMemoryPool = nullptr;
}

void ResTexture::Initialize(const Device* pDevice) { Initialize(pDevice, {}); }

void ResTexture::Initialize(const Device* pDevice, const vk::TextureContent& content) {
    pTexture->Initialize(pDevice, info, pContainer->pCurrentMemoryPool, GetMemoryPoolOffset(), content);
    TextureViewInfoData viewInfo = TextureViewInfoData::MakeDefault();
    viewInfo.dimension = imageDimension;
    viewInfo.format = info.format;
    for (s32 i = 0; i < 4; ++i) viewInfo.channelMapping[i] = channelMapping[i];
    viewInfo.levelCount = info.mipCount;
    viewInfo.layerCount = info.arrayLength;
    viewInfo.pTexture = pTexture;
    GetView().Initialize(pDevice, viewInfo);
}

void ResTexture::Finalize(const Device* pDevice) {
    pTexture->Finalize(pDevice);
    GetView().Finalize(pDevice);
}

void ResTextureFile::InitializeTexture(s32 index, const Device* pDevice) {
    ResTexture& texture = *GetResTexture(index);
    const vk::TextureContent content = OnFileTextureInitialize(texture);   // DEVIATION(texture-host-events)
    OUNCE_DEVIATION(texture-host-events);
    texture.Initialize(pDevice, content);
}

}  // namespace nn::gfx
