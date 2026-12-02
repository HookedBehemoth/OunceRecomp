#include "nn/vfx/vfx_ResourceFile.h"

#include <algorithm>
#include <cstdlib>
#include <memory>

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
            files.pItems[i] = std::construct_at(
                static_cast<ShaderFile*>(memory.Allocate(sizeof(ShaderFile), alignof(ShaderFile))));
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

}  // namespace nn::vfx
