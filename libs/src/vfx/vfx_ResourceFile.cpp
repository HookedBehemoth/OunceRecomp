#include "nn/vfx/vfx_ResourceFile.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>

#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "engine/engine_Virtual.h"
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
    Heap& allocator = *info.pContext->GetHostHeap();
    if (!InitNames(data, allocator)) return false;
    if (!InitShaderFiles(data, info)) return false;
    if (!AddShaders(&*m_Shaders, m_ShaderFiles)) return false;
    if (!AddShaders(&*m_ComputeShaders, m_ComputeShaderFiles)) return false;
    InitTextures(data, info);
    if (!InitMeshes(data, info, name)) return false;
    if (!InitEmitterSetOwners(data, info, name)) return false;
    if (!InitArray(&m_BoundResources, allocator, data.emitterSets.count, alignof(void*))) return false;
    m_IsReady = true;
    return true;
}

// The sets' names, cut to the size
bool Resource::InitNames(const ResourceData& data, Allocator& allocator) {
    if (!InitArray(&m_Names, allocator, data.emitterSets.count, 8)) return false;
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
    Heap& allocator = *info.pContext->GetHostHeap();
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
        m_TextureFiles->push_back({file.fileId, LoadTextureFile(info.pContext->pDevice, file.pFile)});
        const NameTable& table = file.textures;
        for (s32 i = 0; i < table.count; ++i) {
            const s32 found = table.Find(table.ppNames[i]);
            const s32 texture = found >= 0 ? table.GetValue<s32>(found) : -1;
            m_Textures->try_emplace(ParseNumber(table.ppNames[i]), TextureIndex{file.fileId, fileIndex, texture});
        }
    }
}

bool Resource::InitMeshes(const ResourceData& data, const ResourceLoadInfo& info, std::string_view name) {
    s32 meshCount = 0;
    for (s32 i = 0; i < data.meshFiles.count; ++i) meshCount += data.meshFiles[i].meshCount;
    if (!InitArray(&m_Meshes, *info.pContext->GetHostHeap(), meshCount, alignof(MeshPrimitive))) return false;

    for (s32 fileIndex = 0; fileIndex < data.meshFiles.count; ++fileIndex) {
        const MeshFileData& file = data.meshFiles[fileIndex];
        // Every file's meshes start at the first one, as in the engine
        for (s32 i = 0; i < file.meshCount; ++i) {
            const auto* pMesh =
                reinterpret_cast<const MeshFileHeader*>(file.pMeshes + static_cast<s64>(file.meshStride) * i);
            if (!m_Meshes.pItems[i].Init(info.pContext->pDevice, info.pContext->GetHostHeap(), pMesh, name, name)) {
                return false;
            }
        }
        const NameTable& table = file.meshes;
        for (s32 i = 0; i < table.count; ++i) {
            const s32 mesh = table.GetValue<s32>(table.Find(table.ppNames[i]));
            m_Primitives->try_emplace(ParseNumber(table.ppNames[i]), &m_Meshes.pItems[mesh]);
        }
    }
    return true;
}

bool Resource::InitEmitterSetOwners(const ResourceData& data, const ResourceLoadInfo& info, std::string_view name) {
    Heap& allocator = *info.pContext->GetHostHeap();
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

const nn::gfx::Shader* Resource::FindShader(u64 key) const { return Find(*m_Shaders, m_ShaderFiles, key); }

const nn::gfx::Shader* Resource::FindComputeShader(u64 key) const {
    return Find(*m_ComputeShaders, m_ComputeShaderFiles, key);
}

const TextureResource* Resource::FindTexture(u64 textureId) const {
    const auto it = m_Textures->find(textureId);
    if (it == m_Textures->end()) return nullptr;
    return (*m_TextureFiles)[it->second.file].pFile->ppTextures[it->second.texture];
}

namespace {

// f_81272220 / f_812722e0 and f_81269d80 / f_81269f00: each emitter's renderer resources
template <typename F>
void ForEachRendererResource(const ResourceArray<EmitterSetOwner*>& setOwners, F&& fn) {
    for (s32 s = 0; s < setOwners.count; ++s) {
        const EmitterSetOwner& setOwner = *setOwners.pItems[s];
        for (s32 e = 0; e < setOwner.emitterOwnerCount; ++e) {
            const EmitterOwner& owner = *setOwner.ppEmitterOwners[e];
            for (s32 r = 0; r < owner.rendererResourceCount; ++r) fn(*owner.ppRendererResources[r]);
        }
    }
}

}  // namespace

void Resource::RegisterSamplers(const void* pRegister, u64 userData) {
    if (!m_IsReady) return;
    ForEachRendererResource(m_EmitterSetOwners,
                            [&](RendererResource& resource) { resource.RegisterSamplers(pRegister, userData); });
}

void Resource::RegisterTextureViews(const void* pRegister, u64 userData) {
    if (!m_IsReady) return;
    for (const TextureFileEntry& file : *m_TextureFiles) {
        if (file.pFile == nullptr || file.pFile->pTextureDic == nullptr) continue;
        const s32 count = *reinterpret_cast<const s32*>(static_cast<const u8*>(file.pFile->pTextureDic) + 4);
        for (s32 i = 0; i < count; ++i) {
            auto* pTexture = const_cast<TextureResource*>(file.pFile->ppTextures[i]);
            if (pTexture == nullptr) continue;
            nn::gfx::DescriptorSlot slot{};
            engine::CallCode<void>("vfx_texture_view_register", pRegister, &slot, GetTextureView(*pTexture), userData);
            TextureSlotRef(*pTexture) = slot;
        }
    }
    ForEachRendererResource(m_EmitterSetOwners, [](RendererResource& resource) { resource.RegisterTextureViews(); });
}

Primitive* Resource::FindPrimitive(u64 meshId) const {
    const auto it = m_Primitives->find(meshId);
    return it != m_Primitives->end() ? it->second : nullptr;
}

template <typename T>
void FreeArray(ResourceArray<T>* pArray, Heap& allocator) {
    if (pArray->isSetUp != 0 && pArray->pItems != nullptr) {
        std::destroy_n(pArray->pItems, pArray->count);
        allocator.Free(pArray->pItems);
    }
    *pArray = {};
}

namespace {

// What an emitter owner takes, itself first (f_812679a0)
AlignedSize CalcEmitterOwnerMemorySize(const EmitterOwnerState& state, const IndexSpan& ownerIndices,
                                       ModuleFactory& factory) {
    MemorySizeCounter counter;
    counter.Add(sizeof(EmitterOwner), 8);
    const s32 channelCount = state.ownerLayout.count;
    if (channelCount != 0) counter.Add(static_cast<u64>(static_cast<s64>(channelCount)) * sizeof(AttributeChannel), 8);
    if (state.shaderCount > 0) {
        counter.Add(sizeof(void*), 8);
        counter.Add(0x58, 8);
    }
    if (channelCount != 0) {
        counter.Add(static_cast<u64>(static_cast<s64>(state.ownerRecordSize)), 0x10);
        const AlignedSize states = CalcRecordMemorySize(state.ownerLayout, ownerIndices);
        counter.Add(states.size, states.alignment);
    }
    s32 moduleCount = 0;
    for (s32 i = 0; i < state.moduleNames.count; ++i) moduleCount += factory.IsModule(state.moduleNames[i]) ? 1 : 0;
    counter.Add(static_cast<u64>(static_cast<s64>(moduleCount)) * sizeof(ModuleResource*), 8);
    s32 rendererCount = 0;
    for (s32 i = 0; i < state.rendererNames.count; ++i) {
        rendererCount += factory.IsRenderer(state.rendererNames[i]) ? 1 : 0;
    }
    counter.Add(static_cast<u64>(static_cast<s64>(rendererCount)) * sizeof(RendererResource*), 8);
    counter.Add(static_cast<u64>(static_cast<s64>(state.emitterLayout.count)) * sizeof(u16), alignof(u16));
    counter.Add(static_cast<u64>(static_cast<s64>(state.particleLayout.count)) * sizeof(u16), alignof(u16));
    return counter.Get();
}

// What a set takes beside its emitters (f_8126ea70)
AlignedSize CalcSetMemorySize(const EmitterSetOwner& owner) {
    MemorySizeCounter counter;
    const u64 count = static_cast<u64>(static_cast<s64>(owner.pState->emitterCount));
    counter.Add(count * sizeof(EmitterSlot), 8);
    counter.Add(count * sizeof(Emitter*), 8);
    counter.Add(count * sizeof(Emitter*), 8);
    counter.Add(count * sizeof(Emitter*), 8);
    const AlignedSize values =
        CalcAttributeMemorySize(owner.pState->layout, owner.recordIndices, owner.pState->recordSize, 1);
    counter.Add(values.size, values.alignment);
    return counter.Get();
}

// Whether an emitter has a renderer that draws something (f_81271340)
bool IsDrawn(const EmitterOwner& owner) {
    for (s32 i = 0; i < owner.rendererResourceCount; ++i) {
        if (!owner.ppRendererResources[i]->IsDisabled()) return true;
    }
    return false;
}

}  // namespace

void FinalizeEmitterSetOwner(EmitterSetOwner* pOwner, const EmitterSetOwnerFinalizeInfo& info) {
    InitContext& context = *info.pContext;
    Heap& allocator = *context.GetHostHeap();
    const EmitterOwnerFinalizeInfo ownerInfo{info.pContext, 0, pOwner, info.userData};
    if (pOwner->isEmitterOwnerListSetUp == 1) {
        for (s32 i = 0; i < pOwner->emitterOwnerCount; ++i) {
            EmitterOwner* pEmitterOwner = pOwner->ppEmitterOwners[i];
            if (pEmitterOwner == nullptr) continue;
            pEmitterOwner->Finalize(ownerInfo);
            std::destroy_at(pEmitterOwner);
        }
        EmitterOwner** ppOwners = pOwner->ppEmitterOwners;
        pOwner->ppEmitterOwners = nullptr;
        pOwner->emitterOwnerCount = 0;
        pOwner->emitterOwnerCapacity = 0;
        if (ppOwners != nullptr) allocator.Free(ppOwners);
        pOwner->isEmitterOwnerListSetUp = 0;
        pOwner->isEmitterOwnerListFreeNeeded = 0;
    }
    if (pOwner->emitterOwnerMemorySize != 0) {
        allocator.Free(pOwner->pEmitterOwnerMemory);
        pOwner->pEmitterOwnerMemory = nullptr;
        pOwner->emitterOwnerMemorySize = 0;
    }
    if (pOwner->drawOrderSetUp == 1) {
        s32* pDrawOrder = pOwner->pDrawOrder;
        pOwner->pDrawOrder = nullptr;
        pOwner->drawOrderCount = 0;
        pOwner->drawOrderCapacity = 0;
        if (pDrawOrder != nullptr) allocator.Free(pDrawOrder);
        pOwner->drawOrderSetUp = 0;
        pOwner->drawOrderFreeNeeded = 0;
    }
    FreeIndexSpan(&pOwner->recordIndices, allocator);
    if (pOwner->buffer.IsValid()) pOwner->buffer.Finalize();
    if (pOwner->isInPool & 1) {
        context.pGpuHeap->Free(pOwner->bufferPoolOffset);
        pOwner->isInPool = 0;
        pOwner->bufferPoolOffset = 0;
        pOwner->bufferPoolSize = 0;
    }
    if (pOwner->attributes.IsValid()) pOwner->attributes.Finalize(allocator);
    if (pOwner->valueMemorySize != 0) {
        allocator.Free(pOwner->pValueMemory);
        pOwner->pValueMemory = nullptr;
        pOwner->valueMemorySize = 0;
    }
    pOwner->isReady = 0;
    pOwner->pResource = nullptr;
    pOwner->pState = nullptr;
}

namespace {

// g3d_shader_init_caller: the file's code pool, then each variation's first program that makes its shader (the
// callback told of each before). 0: all made; 2: no variation; else the last program's reason
s32 InitializePrograms(const nn::gfx::Device* pDevice, nn::gfx::ResShaderFile* pFile, const void* pCallback) {
    nn::gfx::ResShaderContainer* pContainer = pFile->GetContainer();
    if (pContainer == nullptr) return 2;
    pContainer->Initialize(pDevice);
    const s32 count = pContainer->variationCount;
    if (count == 0) return 2;
    const auto initialize = [&](nn::gfx::ResShaderProgram* pProgram) {
        if (pCallback != nullptr) engine::CallCode<void>("vfx_shader_program_callback", pCallback, pDevice, pProgram);
        return nn::gfx::InitializeShader(pProgram->pShader, pDevice, pProgram);
    };
    for (s32 i = 0; i < count; ++i) {
        nn::gfx::ResShaderProgram* const* ppPrograms = pContainer->pVariations[i].pPrograms;
        if (ppPrograms[0] != nullptr && initialize(ppPrograms[0]) == 0) continue;
        if (ppPrograms[1] != nullptr && initialize(ppPrograms[1]) == 0) continue;
        const s32 result = initialize(ppPrograms[2]);
        if (result == 0) continue;
        if (static_cast<u32>(result - 1) < 3) return result;
        engine::Fatal("vfx: InitializePrograms: a shader program's initialization gave an unknown result");   // nn::detail::UnexpectedDefaultImpl
        std::abort();
    }
    return 0;
}

}  // namespace

bool ShaderFile::Init(const nn::gfx::Device* pDevice, const u8* pFileData, System* pSystem) {
    const auto* pShaderData = reinterpret_cast<const ShaderFileData*>(pFileData);
    if (std::strcmp(pShaderData->pPlatform, "nvn2") != 0) return false;

    pData = pShaderData;
    reserved10 = pShaderData->reserved30;
    reserved18 = 0;
    if (pShaderData->pResShaderFile != nullptr) {
        nn::gfx::ResShaderFile* pFile = nn::gfx::ResShaderFile::ResCast(pShaderData->pResShaderFile);
        if (InitializePrograms(pDevice, pFile, pSystem->GetShaderProgramCallback()) != 0) return false;
        scratchMemorySize = nn::gfx::GetMaxRecommendedScratchMemorySize(pDevice, &pFile, 1);
    }
    isInitialized = 1;
    return true;
}

void ShaderFile::Finalize(const nn::gfx::Device* pDevice, System* /*pSystem*/) {
    isInitialized = 0;
    if (pData->pResShaderFile != nullptr) {
        nn::gfx::ResShaderContainer* pContainer = nn::gfx::ResShaderFile::ResCast(pData->pResShaderFile)->GetContainer();
        // Each variation's shader that was made: the first program's whose is
        for (s32 i = 0; i < pContainer->variationCount; ++i) {
            for (nn::gfx::ResShaderProgram* pProgram : pContainer->pVariations[i].pPrograms) {
                if (pProgram == nullptr || !pProgram->pShader->IsInitialized()) continue;
                nn::gfx::FinalizeShader(pProgram->pShader, pDevice);
                break;
            }
        }
        pContainer->Finalize(pDevice);
    }
    pData = nullptr;
    std::atomic_ref<u32>(reserved18).store(0, std::memory_order_release);
    reserved10 = 0;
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

// f_8126a080, f_8126a090, f_80881400: the owner's set's file's (f_812723b0, f_812723d0, f_812723e0)
const nn::gfx::Shader* FindDrawShader(const EmitterOwner& owner, u64 key) {
    return owner.pSetOwner->pResource->FindShader(key);
}
const TextureResource* FindTexture(const EmitterOwner& owner, u64 textureId) {
    return owner.pSetOwner->pResource->FindTexture(textureId);
}
Primitive* FindPrimitive(const EmitterOwner& owner, u64 meshId) {
    return owner.pSetOwner->pResource->FindPrimitive(meshId);
}

// f_812bd080
s8 FindShaderSlot(const nn::gfx::Shader* pShader, nn::gfx::ShaderStage stage, s32 kind, std::string_view name) {
    const std::string text(name);
    return static_cast<s8>(nn::gfx::FindInterfaceSlot(pShader, stage, kind, text.c_str()));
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
    if (engine::addresses.pVfxTextureInit != nullptr && engine::addresses.pVfxTextureViewInfoDefault != nullptr &&
        engine::addresses.pVfxTextureViewInit != nullptr && pDevice != nullptr &&
        pTexFile->pTextureDic != nullptr && pTexFile->ppTextures != nullptr) {
        const s32 count = *reinterpret_cast<const s32*>(static_cast<const u8*>(pTexFile->pTextureDic) + 4);
        for (s32 i = 0; i < count; ++i) {
            const u8* pRaw = reinterpret_cast<const u8*>(pTexFile->ppTextures[i]);
            if (pRaw == nullptr) continue;
            void* pTexture = *reinterpret_cast<void* const*>(pRaw + 0x80);
            void* pTextureView = *reinterpret_cast<void* const*>(pRaw + 0x88);
            const void* pTexInfo = pRaw + 0x10;
            const u32 dataSize = *reinterpret_cast<const u32*>(pRaw + 0x50);
            const u8* pOwner = *reinterpret_cast<const u8* const*>(pRaw + 0x68);
            const u64* pMipOffset = *reinterpret_cast<const u64* const*>(pRaw + 0x70);
            void* pPool = *reinterpret_cast<void* const*>(pOwner + 0x28);
            const u8* pBase = *reinterpret_cast<const u8* const*>(pOwner + 0x10);
            const u8* pBlock = *reinterpret_cast<const u8* const*>(pOwner + 0x30);
            const s64 offset = static_cast<s64>((pBlock - pBase) + *pMipOffset - 0x10);
            engine::CallCode<void>("vfx_tex_init", engine::addresses.pVfxTextureInit, pTexture, pDevice, pTexInfo,
                                   pPool, offset, dataSize);

            u8 viewInfo[0x48]{};
            engine::CallCode<void>("vfx_texview_default", engine::addresses.pVfxTextureViewInfoDefault, viewInfo);
            viewInfo[0x00] = pRaw[0x5c];
            std::memcpy(viewInfo + 0x04, pRaw + 0x1c, sizeof(u32));
            std::memcpy(viewInfo + 0x08, pRaw + 0x58, sizeof(u32));
            std::memcpy(viewInfo + 0x12, pRaw + 0x16, sizeof(u16));
            std::memcpy(viewInfo + 0x24, pRaw + 0x30, sizeof(u32));
            std::memcpy(viewInfo + 0x30, &pTexture, sizeof(pTexture));
            engine::CallCode<void>("vfx_texview_init", engine::addresses.pVfxTextureViewInit, pTextureView, pDevice,
                                   viewInfo);
        }
    }
    return pTexFile;
}

EmitterSetOwner* ConstructEmitterSetOwner(void* pMemory) {
    return std::construct_at(static_cast<EmitterSetOwner*>(pMemory));
}

bool InitEmitterSetOwner(EmitterSetOwner* pOwner, const EmitterSetData& data, const EmitterSetOwnerInitInfo& info,
                         std::string_view name) {
    InitContext& context = *info.pContext;
    Heap& allocator = *context.GetHostHeap();
    const nn::gfx::Device* pDevice = context.pDevice;
    GpuHeap& gpuHeap = *context.pGpuHeap;

    pOwner->valueMemorySize = 0;
    pOwner->pValueMemory = nullptr;
    pOwner->pResource = info.pResource;
    pOwner->pState = &data;
    pOwner->pName = data.pName;
    pOwner->nameLength = std::strlen(data.pName);

    // The set's own values
    if (!pOwner->attributes.InitChannels(allocator, data.ownerLayout, name)) return false;
    if (!pOwner->attributes.IsEmpty()) {
        const s32 size = data.ownerRecordSize;
        auto* pMemory = static_cast<u8*>(allocator.Allocate(static_cast<u64>(static_cast<s64>(size)), 0x10));
        if (pMemory == nullptr) return false;
        pOwner->pValueMemory = pMemory;
        pOwner->valueMemorySize = static_cast<u64>(static_cast<s64>(size));
        AttributeBufferInitInfo init;
        init.pOwner = pOwner;
        init.pCurveFunctions = info.pCurveFunctions;
        init.unk10 = context.unk28;
        init.pResource = info.pResource;
        if (!pOwner->attributes.InitRecords(allocator, pOwner->pValueMemory, pOwner->valueMemorySize, data.ownerLayout,
                                            size, init, 1, name)) {
            return false;
        }
    }
    if (pOwner->attributes.size != 0) {
        const s32 bufferCount = info.pGpuInfo->bufferCount;
        const s64 size =
            CalcGpuBufferSize(pDevice, static_cast<s64>(pOwner->attributes.size), bufferCount, OwnerBufferUsage);
        const s64 offset = gpuHeap.Allocate(static_cast<u64>(size), GetGpuBufferAlignment(pDevice, OwnerBufferUsage));
        if (offset < 0) return false;
        pOwner->bufferPoolOffset = offset;
        pOwner->bufferPoolSize = static_cast<u64>(size);
        pOwner->isInPool = 1;
        pOwner->buffer.Init(pDevice, gpuHeap.GetMemoryPool(), gpuHeap.GetMemoryPoolType(), pOwner->bufferPoolOffset,
                            pOwner->attributes.size, bufferCount, OwnerBufferUsage, name);
    }

    // The emitter owners
    const s32 count = data.emitterCount;
    EmitterOwner** ppOwners = nullptr;
    if (count != 0) {
        ppOwners = static_cast<EmitterOwner**>(
            allocator.Allocate(static_cast<u64>(static_cast<s64>(count)) * sizeof(EmitterOwner*), 8));
        if (ppOwners == nullptr) return false;
    }
    pOwner->ppEmitterOwners = ppOwners;
    pOwner->emitterOwnerCount = count;
    pOwner->emitterOwnerCapacity = count;
    pOwner->isEmitterOwnerListFreeNeeded = allocator.IsFreeNeeded() ? 1 : 0;
    pOwner->isEmitterOwnerListSetUp = 1;
    if (count != 0) std::fill_n(ppOwners, count, nullptr);

    // Each emitter's spans of its owner's, its own and its particles' channels, for the time it is set up
    IndexSpan* pSpans = nullptr;
    if (count > 0) {
        pSpans = static_cast<IndexSpan*>(
            allocator.Allocate(static_cast<u64>(count) * 3 * sizeof(IndexSpan), alignof(IndexSpan)));
        if (pSpans == nullptr) return false;
        std::uninitialized_value_construct_n(pSpans, static_cast<usize>(count) * 3);
    }
    const auto finish = [&](bool result) {
        for (s32 i = 0; i < count * 3; ++i) FreeIndexSpan(&pSpans[i], allocator);
        if (pSpans != nullptr) allocator.Free(pSpans);
        return result;
    };
    for (s32 i = 0; i < count; ++i) {
        const EmitterOwnerState& state = *data.ppEmitterOwners[i];
        if (!InitIndexSpan(&pSpans[i * 3], allocator, state.ownerLayout) ||
            !InitIndexSpan(&pSpans[i * 3 + 1], allocator, state.emitterLayout) ||
            !InitIndexSpan(&pSpans[i * 3 + 2], allocator, state.particleLayout)) {
            return finish(false);
        }
    }
    MemorySizeCounter counter;
    for (s32 i = 0; i < count; ++i) {
        const AlignedSize size = CalcEmitterOwnerMemorySize(*data.ppEmitterOwners[i], pSpans[i * 3], *info.pFactory);
        counter.Add(size.size, size.alignment);
    }
    const AlignedSize total = counter.Get();
    if (total.size != 0) {
        void* pMemory = allocator.Allocate(total.size, total.alignment);
        if (pMemory == nullptr) return finish(false);
        pOwner->pEmitterOwnerMemory = pMemory;
        pOwner->emitterOwnerMemorySize = total.size;
    }
    LinearAllocator memory;
    if (pOwner->emitterOwnerMemorySize != 0) {
        memory.Init(static_cast<u8*>(pOwner->pEmitterOwnerMemory), pOwner->emitterOwnerMemorySize);
    }
    for (s32 i = 0; i < count; ++i) {
        const EmitterOwnerState& state = *data.ppEmitterOwners[i];
        const AlignedSize size = CalcEmitterOwnerMemorySize(state, pSpans[i * 3], *info.pFactory);
        auto* pMemory = static_cast<u8*>(memory.Allocate(size.size, size.alignment));
        if (pMemory == nullptr) return finish(false);
        EmitterOwner* pEmitterOwner = std::construct_at(reinterpret_cast<EmitterOwner*>(pMemory));
        ppOwners[i] = pEmitterOwner;
        const EmitterOwnerInitInfo init{info.pContext,  info.pFactory, info.pCurveFunctions, info.pGpuInfo,
                                        info.pResource, pOwner,        info.userData,        &pSpans[i * 3 + 1],
                                        &pSpans[i * 3 + 2], pMemory + sizeof(EmitterOwner),
                                        size.size - sizeof(EmitterOwner)};
        if (!pEmitterOwner->Init(state, init, name)) return finish(false);
    }

    // What sets read from it
    const ParticleAttributeBuffer& values = pOwner->attributes;
    values.FindValue(reinterpret_cast<const void**>(&pOwner->pIsBoundingDisabled),
                     CalcNameHash("BoundingSphereInfo/IsBoundingDisabled"), AttributeType::Bool, 1);
    values.FindValue(reinterpret_cast<const void**>(&pOwner->pBoundingRadius),
                     CalcNameHash("BoundingSphereInfo/BoundingRadius"), AttributeType::Float, 1);
    values.FindValue(reinterpret_cast<const void**>(&pOwner->pBoundingOffset),
                     CalcNameHash("BoundingSphereInfo/BoundingOffset"), AttributeType::Float3, 1);
    values.FindValue(reinterpret_cast<const void**>(&pOwner->pSortingOffset),
                     CalcNameHash("EmitterSetRenderSettings/SortingOffset"), AttributeType::Float, 1);
    if (!InitIndexSpan(&pOwner->recordIndices, allocator, data.layout)) return finish(false);
    pOwner->memorySize = CalcSetMemorySize(*pOwner);
    pOwner->gpuMemorySize = {};

    bool isOccluderCulled = false;
    for (s32 i = 0; i < pOwner->emitterOwnerCount; ++i) {
        const EmitterOwner& owner = *pOwner->ppEmitterOwners[i];
        if (((owner.isEndless ^ 1) | owner.isEndlessIgnored) & 1) {
            isOccluderCulled = true;
            break;
        }
    }
    pOwner->isOccluderCulled = isOccluderCulled ? 1 : 0;

    // The emitters that something draws (f_81271e80 makes the list)
    s32 drawnCount = 0;
    for (s32 i = 0; i < count; ++i) drawnCount += IsDrawn(*ppOwners[i]) ? 1 : 0;
    if (drawnCount > 0) {
        auto* pDrawOrder = static_cast<s32*>(
            allocator.Allocate(static_cast<u64>(drawnCount) * sizeof(s32), alignof(s32)));
        if (pDrawOrder == nullptr) return finish(false);
        pOwner->pDrawOrder = pDrawOrder;
        pOwner->drawOrderCount = drawnCount;
        pOwner->drawOrderCapacity = drawnCount;
        pOwner->drawOrderFreeNeeded = allocator.IsFreeNeeded() ? 1 : 0;
        pOwner->drawOrderSetUp = 1;
        s32 index = 0;
        for (s32 i = 0; i < count; ++i) {
            if (IsDrawn(*ppOwners[i])) pDrawOrder[index++] = i;
        }
    }
    pOwner->isReady = 1;
    return finish(true);
}

void ReleaseShaderFiles(ResourceArray<ShaderFile*>& files, Heap& allocator, const nn::gfx::Device* pDevice,
                        System* pSystem) {
    if (files.isSetUp == 0) return;
    for (s32 i = 0; i < files.count; ++i) {
        if (files.pItems[i] != nullptr && files.pItems[i]->IsInitialized()) {
            files.pItems[i]->Finalize(pDevice, pSystem);
        }
    }
    FreeArray(&files, allocator);
}

void Resource::Release(const ResourceLoadInfo& info) {
    m_IsReady = false;
    Heap& allocator = *info.pContext->GetHostHeap();

    if (m_EmitterSetOwners.isSetUp != 0) {
        const EmitterSetOwnerFinalizeInfo ownerInfo{info.pContext, this, info.userData};
        for (s32 i = 0; i < m_EmitterSetOwners.count; ++i) {
            if (m_EmitterSetOwners.pItems[i] != nullptr) {
                FinalizeEmitterSetOwner(m_EmitterSetOwners.pItems[i], ownerInfo);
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
    m_Primitives->clear();
    m_Textures->clear();
    for (TextureFileEntry& entry : *m_TextureFiles) {
        if (entry.pFile != nullptr && engine::addresses.pVfxTextureFinalize != nullptr &&
            engine::addresses.pVfxTextureViewFinalize != nullptr && info.pContext != nullptr &&
            info.pContext->pDevice != nullptr && entry.pFile->pTextureDic != nullptr &&
            entry.pFile->ppTextures != nullptr) {
            const s32 count = *reinterpret_cast<const s32*>(static_cast<const u8*>(entry.pFile->pTextureDic) + 4);
            for (s32 i = 0; i < count; ++i) {
                const u8* pRaw = reinterpret_cast<const u8*>(entry.pFile->ppTextures[i]);
                if (pRaw == nullptr) continue;
                void* pTexture = *reinterpret_cast<void* const*>(pRaw + 0x80);
                void* pTextureView = *reinterpret_cast<void* const*>(pRaw + 0x88);
                engine::CallCode<void>("vfx_texview_finalize", engine::addresses.pVfxTextureViewFinalize, pTextureView,
                                       info.pContext->pDevice);
                engine::CallCode<void>("vfx_tex_finalize", engine::addresses.pVfxTextureFinalize, pTexture,
                                       info.pContext->pDevice);
            }
        }
        if (entry.pFile != nullptr && entry.pFile->pMemoryPool != nullptr &&
            entry.pFile->pMemoryPool == entry.pFile->pOwnedMemoryPool) {
            entry.pFile->pMemoryPool->Finalize();
            entry.pFile->pOwnedMemoryPool = nullptr;
        }
    }
    m_TextureFiles->clear();

    FreeArray(&m_NameViews, allocator);
    FreeArray(&m_Names, allocator);

    ReleaseShaderFiles(m_ShaderFiles, allocator, info.pContext->pDevice, info.pSystem);
    ReleaseShaderFiles(m_ComputeShaderFiles, allocator, info.pContext->pDevice, info.pSystem);
    if (m_pShaderFileMemory != nullptr) {
        allocator.Free(m_pShaderFileMemory);
        m_pShaderFileMemory = nullptr;
        m_ShaderFileMemorySize = 0;
    }

    m_Shaders->clear();
    m_ComputeShaders->clear();
    m_ReferenceCount = 0;
    m_pData = nullptr;
    m_Unk31 = 0;
}

}  // namespace nn::vfx
