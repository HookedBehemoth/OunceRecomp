#include "nn/vfx/vfx_ResourceFile.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <memory>

#include "nn/gfx/gfx_MemoryPool.h"
#include "nn/util/util_BinaryFormat.h"
#include "nn/util/util_Memory.h"

namespace nn::vfx {
namespace {

u64 ParseNumber(const char* pText) { return std::strtoull(pText, nullptr, 10); }

}  // namespace

bool Resource::Load(const ResourceData& data, const ResourceLoadInfo& info, u32 id, std::string_view name) {
    m_ReferenceCount = 0;
    m_Unk31 = 0;
    m_pData = &data;
    m_Id = id;
    Allocator& allocator = *info.pContext->pHeap;
    if (!InitNames(data, allocator)) return false;
    if (!InitShaderFiles(data, info)) return false;
    if (!AddShaders(&m_Shaders, m_ShaderFiles)) return false;
    if (!AddShaders(&m_ComputeShaders, m_ComputeShaderFiles)) return false;
    InitTextures(data, info);
    if (!InitMeshes(data, info, name)) return false;
    if (!InitEmitterSetOwners(data, info, name)) return false;
    if (!InitArray(&m_BoundResources, allocator, data.emitterSets.count, alignof(void*))) return false;
    m_IsReady = true;
    return true;
}

// The sets' names, cut to the size
bool Resource::InitNames(const ResourceData& data, Allocator& allocator) {
    if (!InitArray(&m_Names, allocator, data.emitterSets.count, alignof(Name))) return false;
    if (!InitArray(&m_NameViews, allocator, data.emitterSets.count, alignof(char*))) return false;
    for (s32 i = 0; i < m_Names.count; ++i) {
        const char* pName = data.emitterSets[i].pName;
        char* pText = m_Names.pItems[i].text;
        const usize length = std::find(pName, pName + NameSize - 1, '\0') - pName;
        std::copy_n(pName, length, pText);
        pText[length] = '\0';
        m_NameViews.pItems[i] = {pText, length};
    }
    return true;
}

bool Resource::InitShaderFiles(const ResourceData& data, const ResourceLoadInfo& info) {
    Allocator& allocator = *info.pContext->pHeap;
    const s32 shaderCount = data.shaderFiles.count;
    const s32 computeCount = data.computeShaderFiles.count;
    if (shaderCount != 0 && !InitArray(&m_ShaderFiles, allocator, shaderCount, alignof(ShaderFile*))) return false;
    if (computeCount != 0 && !InitArray(&m_ComputeShaderFiles, allocator, computeCount, alignof(ShaderFile*))) {
        return false;
    }
    if (shaderCount + computeCount == 0) return true;

    const u64 memorySize = sizeof(ShaderFile) * (shaderCount + computeCount);
    m_pShaderFileMemory = allocator.Allocate(memorySize, alignof(ShaderFile));
    if (m_pShaderFileMemory == nullptr) {
        Release(info);
        return false;
    }
    m_ShaderFileMemorySize = memorySize;
    LinearAllocator memory;
    memory.Init(static_cast<u8*>(m_pShaderFileMemory), m_ShaderFileMemorySize);
    const auto initFiles = [&](ResourceArray<ShaderFile*>& files, const ResourceList<u8>& list) {
        for (s32 i = 0; i < files.count; ++i) {
            files.pItems[i] = std::construct_at(memory.Allocate<ShaderFile>());
            if (!files.pItems[i]->Init(info.pContext->pDevice, &list[i], info.pSystem)) return false;
        }
        return true;
    };
    if (initFiles(m_ShaderFiles, data.shaderFiles) && initFiles(m_ComputeShaderFiles, data.computeShaderFiles)) {
        return true;
    }
    Release(info);
    return false;
}

// False: a file's table does not have one of its own names
bool Resource::AddShaders(ShaderMap* pMap, const ResourceArray<ShaderFile*>& files) {
    for (s32 file = 0; file < files.count; ++file) {
        const NameTable& table = files.pItems[file]->pData->shaders;
        for (s32 i = 0; i < table.count; ++i) {
            const s32 found = table.Find(table.ppNames[i]);
            if (found < 0) return false;
            pMap->try_emplace(ParseNumber(table.ppNames[i]), ShaderIndex{file, table.GetValue<s32>(found)});
        }
    }
    return true;
}

void Resource::InitTextures(const ResourceData& data, const ResourceLoadInfo& info) {
    for (s32 fileIndex = 0; fileIndex < data.textureFiles.count; ++fileIndex) {
        const TextureFileData& file = data.textureFiles[fileIndex];
        m_TextureFiles.push_back({file.fileId, LoadTextureFile(info.pContext->pDevice, file.pFile)});
        const NameTable& table = file.textures;
        for (s32 i = 0; i < table.count; ++i) {
            const s32 found = table.Find(table.ppNames[i]);
            const s32 texture = found >= 0 ? table.GetValue<s32>(found) : -1;
            m_Textures.try_emplace(ParseNumber(table.ppNames[i]), TextureIndex{file.fileId, fileIndex, texture});
        }
    }
}

bool Resource::InitMeshes(const ResourceData& data, const ResourceLoadInfo& info, std::string_view name) {
    s32 meshCount = 0;
    for (s32 i = 0; i < data.meshFiles.count; ++i) meshCount += data.meshFiles[i].meshCount;
    if (!InitArray(&m_Meshes, *info.pContext->pHeap, meshCount, alignof(FileMesh))) return false;

    for (s32 fileIndex = 0; fileIndex < data.meshFiles.count; ++fileIndex) {
        const MeshFileData& file = data.meshFiles[fileIndex];
        // Every file's meshes start at the first one, as in the engine
        for (s32 i = 0; i < file.meshCount; ++i) {
            const u8* pMesh = file.pMeshes + static_cast<s64>(file.meshStride) * i;
            if (!m_Meshes.pItems[i].Init(info.pContext->pDevice, info.pContext->pHeap, pMesh, name)) return false;
        }
        const NameTable& table = file.meshes;
        for (s32 i = 0; i < table.count; ++i) {
            const s32 mesh = table.GetValue<s32>(table.Find(table.ppNames[i]));
            m_Primitives.try_emplace(ParseNumber(table.ppNames[i]), &m_Meshes.pItems[mesh]);
        }
    }
    return true;
}

bool Resource::InitEmitterSetOwners(const ResourceData& data, const ResourceLoadInfo& info, std::string_view name) {
    Allocator& allocator = *info.pContext->pHeap;
    const s32 count = data.emitterSets.count;
    if (!InitArray(&m_EmitterSetOwners, allocator, count, alignof(EmitterSetOwner*))) return false;
    if (count == 0) return true;

    const EmitterSetOwnerInitInfo ownerInfo{info.pContext, info.pFactories->pModuleFactory,
                                            info.pFactories->pCurveFunctions, this, &info.pSystem->GpuInfoRef(),
                                            info.userData};
    const u64 memorySize = EmitterSetOwnerSize * count;
    m_pOwnerMemory = allocator.Allocate(memorySize, alignof(EmitterSetOwner));
    if (m_pOwnerMemory == nullptr) return false;
    m_OwnerMemorySize = memorySize;
    LinearAllocator memory;
    memory.Init(static_cast<u8*>(m_pOwnerMemory), m_OwnerMemorySize);
    for (s32 i = 0; i < count; ++i) {
        EmitterSetOwner* pOwner =
            ConstructEmitterSetOwner(memory.Allocate(EmitterSetOwnerSize, alignof(EmitterSetOwner)));
        m_EmitterSetOwners.pItems[i] = pOwner;
        if (!InitEmitterSetOwner(pOwner, data.emitterSets[i], ownerInfo, name)) return false;
    }
    return true;
}

const nn::gfx::Shader* Resource::Find(const ShaderMap& map, const ResourceArray<ShaderFile*>& files, u64 key) {
    const auto it = map.find(key);
    return it != map.end() ? files.pItems[it->second.file]->GetShader(it->second.shader) : nullptr;
}

const nn::gfx::Shader* Resource::FindShader(u64 key) const { return Find(m_Shaders, m_ShaderFiles, key); }

const nn::gfx::Shader* Resource::FindComputeShader(u64 key) const {
    return Find(m_ComputeShaders, m_ComputeShaderFiles, key);
}

const TextureResource* Resource::FindTexture(u64 textureId) const {
    const auto it = m_Textures.find(textureId);
    if (it == m_Textures.end()) return nullptr;
    return m_TextureFiles[it->second.file].pFile->ppTextures[it->second.texture];
}

Primitive* Resource::FindPrimitive(u64 meshId) const {
    const auto it = m_Primitives.find(meshId);
    return it != m_Primitives.end() ? it->second : nullptr;
}

template <typename T>
void FreeArray(ResourceArray<T>* pArray, Allocator& allocator) {
    if (pArray->isSetUp != 0 && pArray->pItems != nullptr) {
        std::destroy_n(pArray->pItems, pArray->count);
        allocator.Free(pArray->pItems);
    }
    *pArray = {};
}

u64 CalcEmitterOwnerMemorySize(const EmitterOwnerState& state, const EmitterSetOwnerInitInfo& info) {
    MemorySizeCounter counter;
    counter.Add(sizeof(EmitterOwner), alignof(EmitterOwner));
    const s32 count = state.ownerLayout.count;
    if (count > 0) counter.Add(static_cast<u64>(count) * 0x30, alignof(void*));
    if (state.shaderCount > 0) {
        counter.Add(sizeof(void*), alignof(void*));
        counter.Add(0x58, alignof(void*));
    }
    if (state.ownerRecordSize > 0) counter.Add(static_cast<u64>(state.ownerRecordSize), 0x10);
    if (count > 0) {
        // Reserve space for channel records and module/renderer pointer tables.
        counter.Add(static_cast<u64>(count) * 0x40, alignof(void*));
    }
    s32 moduleCount = 0;
    for (s32 i = 0; i < state.moduleNames.count; ++i) {
        moduleCount += info.pFactory->IsModule(state.moduleNames[i]) ? 1 : 0;
    }
    counter.Add(static_cast<u64>(moduleCount) * sizeof(ModuleResource*), alignof(ModuleResource*));
    s32 rendererCount = 0;
    for (s32 i = 0; i < state.rendererNames.count; ++i) {
        rendererCount += info.pFactory->IsRenderer(state.rendererNames[i]) ? 1 : 0;
    }
    counter.Add(static_cast<u64>(rendererCount) * sizeof(RendererModuleResource*), alignof(RendererModuleResource*));
    counter.Add(512, 0x10);
    return counter.Get().size;
}

AlignedSize CalcSetMemorySize(const EmitterSetOwner& owner) {
    MemorySizeCounter counter;
    const s32 count = owner.pState != nullptr ? owner.pState->emitterCount : 0;
    if (count > 0) {
        counter.Add(static_cast<u64>(count) * 0x30, alignof(void*));
        counter.Add(static_cast<u64>(count) * sizeof(Emitter*), alignof(Emitter*));
        counter.Add(static_cast<u64>(count) * sizeof(Emitter*), alignof(Emitter*));
        counter.Add(static_cast<u64>(count) * sizeof(Emitter*), alignof(Emitter*));
    }
    if (owner.pState != nullptr && owner.pState->recordSize > 0) {
        counter.Add(static_cast<u64>(owner.pState->recordSize), 0x10);
    }
    return counter.Get();
}

void FinalizeEmitterSetOwner(EmitterSetOwner* pOwner, Allocator& allocator) {
    if (pOwner == nullptr) return;
    if (pOwner->ppEmitterOwners != nullptr) {
        const s32 count = pOwner->pState != nullptr ? pOwner->pState->emitterCount : 0;
        for (s32 i = 0; i < count; ++i) {
            if (pOwner->ppEmitterOwners[i] != nullptr) pOwner->ppEmitterOwners[i]->EmitterOwner::~EmitterOwner();
        }
        allocator.Free(const_cast<EmitterOwner**>(pOwner->ppEmitterOwners));
        pOwner->ppEmitterOwners = nullptr;
    }
    if (pOwner->pEmitterOwnerMemory != nullptr) {
        allocator.Free(pOwner->pEmitterOwnerMemory);
        pOwner->pEmitterOwnerMemory = nullptr;
        pOwner->emitterOwnerMemorySize = 0;
    }
    if (pOwner->drawOrderSetUp != 0 && pOwner->pDrawOrder != nullptr) {
        allocator.Free(const_cast<s32*>(pOwner->pDrawOrder));
        pOwner->pDrawOrder = nullptr;
        pOwner->drawOrderCount = 0;
        pOwner->drawOrderCapacity = 0;
        pOwner->drawOrderSetUp = 0;
    }
    if (pOwner->buffer.IsValid()) pOwner->buffer.Finalize();
    pOwner->pState = nullptr;
    pOwner->pResource = nullptr;
}

bool ShaderFile::Init(const nn::gfx::Device* /*pDevice*/, const u8* pFileData, System* /*pSystem*/) {
    if (pFileData == nullptr) return false;
    const auto* pShaderData = reinterpret_cast<const ShaderFileData*>(pFileData);
    if (pShaderData->pPlatform == nullptr || std::strcmp(pShaderData->pPlatform, "nvn2") != 0) return false;

    pData = pShaderData;
    scratchMemorySize = 0;
    reserved18 = 0;
    if (pShaderData->pResShaderFile != nullptr) {
        nn::util::BinaryFileHeader& header = pShaderData->pResShaderFile->header;
        if (!header.IsRelocated()) {
            if (nn::util::RelocationTable* pTable = header.GetRelocationTable()) pTable->Relocate();
        }
    }
    isInitialized = 1;
    return true;
}

void ShaderFile::Finalize(const nn::gfx::Device* /*pDevice*/, System* /*pSystem*/) {
    pData = nullptr;
    scratchMemorySize = 0;
    reserved18 = 0;
    isInitialized = 0;
}

const nn::gfx::Shader* ShaderFile::GetShader(s32 index) const {
    if (pData == nullptr || pData->pResShaderFile == nullptr || index < 0) return nullptr;
    const nn::gfx::ResShaderContainer* pContainer = pData->pResShaderFile->GetContainer();
    if (pContainer == nullptr || pContainer->pVariations == nullptr) return nullptr;
    const nn::gfx::ResShaderVariation& variation = pContainer->pVariations[index];
    for (const nn::gfx::ResShaderProgram* pProgram : variation.pPrograms) {
        if (pProgram == nullptr) continue;
        if (pProgram->pShader != nullptr && pProgram->pShader->IsInitialized()) return pProgram->pShader;
    }
    return nullptr;
}

const nn::gfx::Shader* FindComputeShader(const EmitterSetOwner& setOwner, u64 key) {
    return setOwner.pResource != nullptr ? setOwner.pResource->FindComputeShader(key) : nullptr;
}

TextureFile* LoadTextureFile(const nn::gfx::Device* pDevice, const void* pFile) {
    if (pFile == nullptr) return nullptr;
    auto* pTexFile = static_cast<TextureFile*>(const_cast<void*>(pFile));
    if (!pTexFile->header.IsRelocated()) {
        if (nn::util::RelocationTable* pTable = pTexFile->header.GetRelocationTable()) pTable->Relocate();
    }
    if (pTexFile->pTextureDataBlock != nullptr && pTexFile->pMemoryPool != nullptr) {
        const u32 blockSize = pTexFile->pTextureDataBlock->GetBlockSize();
        if (blockSize > sizeof(nn::util::BinaryBlockHeader)) {
            constexpr u32 kTexPoolFlags = 0x21;  // CpuInvisible | GpuCached
            pTexFile->pMemoryPool->Init(
                pDevice, {kTexPoolFlags, blockSize - static_cast<u32>(sizeof(nn::util::BinaryBlockHeader)),
                          const_cast<nn::util::BinaryBlockHeader*>(pTexFile->pTextureDataBlock + 1), 0});
            pTexFile->pOwnedMemoryPool = pTexFile->pMemoryPool;
            pTexFile->memoryPoolOffset = 0;
        }
    }
    return pTexFile;
}

EmitterSetOwner* ConstructEmitterSetOwner(void* pMemory) {
    return std::construct_at(static_cast<EmitterSetOwner*>(pMemory));
}

bool InitEmitterSetOwner(EmitterSetOwner* pOwner, const EmitterSetData& data, const EmitterSetOwnerInitInfo& info,
                         std::string_view name) {
    if (pOwner == nullptr || info.pContext == nullptr || info.pContext->pHeap == nullptr) return false;
    Allocator& allocator = *info.pContext->pHeap;

    pOwner->pResource = info.pResource;
    pOwner->pState = &data;
    pOwner->pName = data.pName;
    pOwner->nameLength = data.pName != nullptr ? std::strlen(data.pName) : 0;

    const s32 count = data.emitterCount;
    if (count > 0) {
        auto** ppOwners = allocator.Allocate<EmitterOwner*>(count);
        if (ppOwners == nullptr) return false;
        std::fill_n(ppOwners, count, nullptr);
        pOwner->ppEmitterOwners = ppOwners;

        MemorySizeCounter totalCounter;
        for (s32 i = 0; i < count; ++i) {
            totalCounter.Add(CalcEmitterOwnerMemorySize(*data.ppEmitterOwners[i], info), alignof(EmitterOwner));
        }
        const AlignedSize totalSize = totalCounter.Get();
        void* pMem = allocator.Allocate(totalSize.size, totalSize.alignment);
        if (pMem == nullptr) {
            FinalizeEmitterSetOwner(pOwner, allocator);
            return false;
        }
        pOwner->pEmitterOwnerMemory = pMem;
        pOwner->emitterOwnerMemorySize = totalSize.size;

        LinearAllocator ownerMem;
        ownerMem.Init(static_cast<u8*>(pMem), totalSize.size);
        for (s32 i = 0; i < count; ++i) {
            auto* pEmitterOwner = std::construct_at(ownerMem.Allocate<EmitterOwner>());
            ppOwners[i] = pEmitterOwner;
            const u64 subSize = CalcEmitterOwnerMemorySize(*data.ppEmitterOwners[i], info) - sizeof(EmitterOwner);
            u8* pSubMem = ownerMem.Allocate<u8>(subSize, 0x10);
            static constexpr IndexSpan kEmptySpan{};
            const EmitterOwnerInitInfo ownerInit{info.pContext, info.pFactory, info.pCurveFunctions, info.pGpuInfo,
                                                 info.pResource, pOwner, 0, &kEmptySpan, &kEmptySpan, pSubMem, subSize};
            if (!pEmitterOwner->Init(*data.ppEmitterOwners[i], ownerInit, name)) {
                FinalizeEmitterSetOwner(pOwner, allocator);
                return false;
            }
        }
    }

    pOwner->memorySize = CalcSetMemorySize(*pOwner);
    if (count > 0) {
        auto* pDrawOrder = allocator.Allocate<s32>(count);
        if (pDrawOrder == nullptr) {
            FinalizeEmitterSetOwner(pOwner, allocator);
            return false;
        }
        for (s32 i = 0; i < count; ++i) pDrawOrder[i] = i;
        pOwner->pDrawOrder = pDrawOrder;
        pOwner->drawOrderCount = count;
        pOwner->drawOrderCapacity = count;
        pOwner->drawOrderSetUp = 1;
        pOwner->drawOrderFreeNeeded = allocator.IsFreeNeeded() ? 1 : 0;
    }
    return true;
}

void Resource::Release(const ResourceLoadInfo& info) {
    m_IsReady = false;
    Allocator& allocator = *info.pContext->pHeap;

    if (m_EmitterSetOwners.isSetUp != 0) {
        for (s32 i = 0; i < m_EmitterSetOwners.count; ++i) {
            if (m_EmitterSetOwners.pItems[i] != nullptr) {
                FinalizeEmitterSetOwner(m_EmitterSetOwners.pItems[i], allocator);
                std::destroy_at(m_EmitterSetOwners.pItems[i]);
            }
        }
        FreeArray(&m_EmitterSetOwners, allocator);
    }
    if (m_pOwnerMemory != nullptr) {
        allocator.Free(m_pOwnerMemory);
        m_pOwnerMemory = nullptr;
        m_OwnerMemorySize = 0;
    }

    FreeArray(&m_BoundResources, allocator);

    if (m_Meshes.isSetUp != 0) {
        for (s32 i = 0; i < m_Meshes.count; ++i) {
            m_Meshes.pItems[i].Finalize(info.pContext->pDevice, &allocator);
        }
        FreeArray(&m_Meshes, allocator);
    }
    m_Primitives.clear();
    m_Textures.clear();
    for (TextureFileEntry& entry : m_TextureFiles) {
        if (entry.pFile != nullptr && entry.pFile->pMemoryPool != nullptr &&
            entry.pFile->pMemoryPool == entry.pFile->pOwnedMemoryPool) {
            entry.pFile->pMemoryPool->Finalize();
            entry.pFile->pOwnedMemoryPool = nullptr;
        }
    }
    m_TextureFiles.clear();

    FreeArray(&m_NameViews, allocator);
    FreeArray(&m_Names, allocator);

    if (m_ShaderFiles.isSetUp != 0) {
        for (s32 i = 0; i < m_ShaderFiles.count; ++i) {
            if (m_ShaderFiles.pItems[i] != nullptr && m_ShaderFiles.pItems[i]->IsInitialized()) {
                m_ShaderFiles.pItems[i]->Finalize(info.pContext->pDevice, info.pSystem);
            }
        }
        FreeArray(&m_ShaderFiles, allocator);
    }
    if (m_ComputeShaderFiles.isSetUp != 0) {
        for (s32 i = 0; i < m_ComputeShaderFiles.count; ++i) {
            if (m_ComputeShaderFiles.pItems[i] != nullptr && m_ComputeShaderFiles.pItems[i]->IsInitialized()) {
                m_ComputeShaderFiles.pItems[i]->Finalize(info.pContext->pDevice, info.pSystem);
            }
        }
        FreeArray(&m_ComputeShaderFiles, allocator);
    }
    if (m_pShaderFileMemory != nullptr) {
        allocator.Free(m_pShaderFileMemory);
        m_pShaderFileMemory = nullptr;
        m_ShaderFileMemorySize = 0;
    }

    m_Shaders.clear();
    m_ComputeShaders.clear();
    m_ReferenceCount = 0;
    m_pData = nullptr;
    m_Unk31 = 0;
}

}  // namespace nn::vfx
