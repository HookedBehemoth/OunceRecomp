#pragma once

#include <string_view>
#include <unordered_map>
#include <vector>

#include "nn/gfx/gfx_MemoryPool.h"
#include "nn/gfx/gfx_Shader.h"
#include "nn/types.h"
#include "nn/util/util_BinaryFormat.h"
#include "nn/vfx/vfx_EmitterInit.h"
#include "nn/vfx/vfx_LinearAllocator.h"
#include "nn/vfx/vfx_Primitive.h"
#include "nn/vfx/vfx_Resource.h"
#include "nn/vfx/vfx_System.h"

namespace nn::vfx {

/// An effect set in an effect file
using EmitterSetData = EmitterSetOwnerState;

/// A shader file in an effect file. The shaders' keys, as text: their indices
struct ShaderFileData {
    nn::gfx::ResShaderFile* pResShaderFile = nullptr;
    u8 reserved08[8] = {};
    NameTable shaders{};
    u64 reserved30 = 0;
    const char* pPlatform = nullptr;
};
static_assert(NN_OFFSETOF(ShaderFileData, shaders) == 0x10);
static_assert(NN_OFFSETOF(ShaderFileData, pPlatform) == 0x38);

/// Textures in an effect file
struct TextureFileData {
    const void* pFile = nullptr;
    u8 reserved08[8] = {};
    NameTable textures{};     // the textures' numbers, as text: their indices in the file
    u64 fileId = 0;
};
static_assert(sizeof(TextureFileData) == 0x38);

/// Meshes in an effect file
struct MeshFileData {
    u8 reserved00[8] = {};
    NameTable meshes{};       // the meshes' numbers, as text: their indices in the file
    const u8* pMeshes = nullptr;
    s32 meshCount = 0;
    s32 meshStride = 0;
};
static_assert(NN_OFFSETOF(MeshFileData, meshCount) == 0x30);

/// An effect file
struct ResourceData {
    u8 reserved00[0x30] = {};
    ResourceList<EmitterSetData> emitterSets{};
    u8 reserved40[0x20] = {};
    ResourceList<u8> shaderFiles{};
    ResourceList<u8> computeShaderFiles{};
    ResourceList<TextureFileData> textureFiles{};
    ResourceList<MeshFileData> meshFiles{};
};
static_assert(NN_OFFSETOF(ResourceData, shaderFiles) == 0x60);
static_assert(NN_OFFSETOF(ResourceData, meshFiles) == 0x90);

/// What makes a file's parts
struct ResourceFactories {
    u8 reserved00[0x10] = {};
    CurveFunctionSource* pCurveFunctions = nullptr;
    ModuleFactory* pModuleFactory = nullptr;
};

struct ResourceLoadInfo {
    ResourceFactories* pFactories = nullptr;
    System* pSystem = nullptr;
    InitContext* pContext = nullptr;
    u64 userData = 0;
};

struct EmitterSetName {
    const char* pText = nullptr;
    u64 length = 0;
};

class Resource;

struct EmitterSetOwnerInitInfo {
    InitContext* pContext = nullptr;
    ModuleFactory* pFactory = nullptr;
    CurveFunctionSource* pCurveFunctions = nullptr;
    Resource* pResource = nullptr;
    SystemGpuInfo* pGpuInfo = nullptr;
    u64 userData = 0;
};

/// A shader file in use
struct ShaderFile {
    const ShaderFileData* pData = nullptr;
    u64 scratchMemorySize = 0;
    u64 reserved10 = 0;
    u32 reserved18 = 0;
    u8 isInitialized = 0;
    u8 reserved1d[3] = {};

    bool Init(const nn::gfx::Device* pDevice, const u8* pFileData, System* pSystem);
    void Finalize(const nn::gfx::Device* pDevice, System* pSystem);
    bool IsInitialized() const { return isInitialized != 0; }
    const nn::gfx::Shader* GetShader(s32 index) const;   // f_81279ec0
};
static_assert(sizeof(ShaderFile) == 0x20);

/// A texture file in use
struct TextureFile {
    nn::util::BinaryFileHeader header{};
    u8 reserved20[8] = {};
    const TextureResource* const* ppTextures = nullptr;
    const nn::util::BinaryBlockHeader* pTextureDataBlock = nullptr;
    const void* pTextureDic = nullptr;
    nn::gfx::MemoryPool* pMemoryPool = nullptr;
    nn::gfx::MemoryPool* pOwnedMemoryPool = nullptr;
    u64 memoryPoolOffset = 0;
};
static_assert(NN_OFFSETOF(TextureFile, ppTextures) == 0x28);
static_assert(NN_OFFSETOF(TextureFile, pMemoryPool) == 0x40);

struct MeshBufferStorage;

/// A mesh of an effect file
class FileMesh final : public MeshPrimitive {
public:
    bool Init(const nn::gfx::Device* pDevice, Heap* pHeap, const u8* pMeshData, std::string_view name);
    void Finalize(const nn::gfx::Device* pDevice, Heap* pAllocator);
    nn::util::Float3 GetPosition(s32 index) const override;
    nn::util::Float3 GetNormal(s32 index) const override;
    nn::util::Float4 GetColor0(s32 index) const override;

private:
    static constexpr s32 kMaxInlineVertexBuffers = 6;
    VertexBufferRecord m_InlineVertexBuffers[kMaxInlineVertexBuffers]{};
    std::vector<MeshBufferStorage>* m_pVertexBuffersStorage = nullptr;
    MeshBufferStorage* m_pIndexBufferStorage = nullptr;
    bool m_OwnsVertexBufferArray = false;
    // the file's data of the attributes named NnVfx3VertexAttrPosition0, Normal0 and Color0 (the engine's +0xf8,
    // +0x100, +0x118)
    const f32* m_pPositions = nullptr;
    const f32* m_pNormals = nullptr;
    const f32* m_pColors0 = nullptr;
    u8 m_Reserved120[0x350 - 0x120] = {};
};
static_assert(sizeof(FileMesh) == 0x350);

/// Puts a file's textures in GPU memory and makes their views
TextureFile* LoadTextureFile(const nn::gfx::Device* pDevice, const void* pFile);
/// A set's owner
constexpr u64 EmitterSetOwnerSize = 0x220;
EmitterSetOwner* ConstructEmitterSetOwner(void* pMemory);
/// f_81271340: false leaves what it set up for FinalizeEmitterSetOwner
bool InitEmitterSetOwner(EmitterSetOwner* pOwner, const EmitterSetData& data, const EmitterSetOwnerInitInfo& info,
                         std::string_view name);
/// What a set owner is given back with (f_81273c00 makes it)
struct EmitterSetOwnerFinalizeInfo {
    InitContext* pContext = nullptr;
    const Resource* pResource = nullptr;
    u64 userData = 0;
};
/// f_81271f80
void FinalizeEmitterSetOwner(EmitterSetOwner* pOwner, const EmitterSetOwnerFinalizeInfo& info);

/// An effect file in use: its sets, and its shaders, textures and meshes by their numbers
class Resource {
public:
    virtual ~Resource() = default;

    /// False: no effects. name: for the memory's log
    bool Load(const ResourceData& data, const ResourceLoadInfo& info, u32 id, std::string_view name);
    void Release(const ResourceLoadInfo& info);

    /// Null: not in this file
    const nn::gfx::Shader* FindShader(u64 key) const;          // f_81275060
    const nn::gfx::Shader* FindComputeShader(u64 key) const;   // f_812751a0
    const TextureResource* FindTexture(u64 textureId) const;   // f_812752e0
    Primitive* FindPrimitive(u64 meshId) const;                // f_812753e0
    const EmitterSetOwner* FindEmitterSetOwner(s32 index) const {   // f_81274f70
        if (index < 0 || !m_IsReady || index >= m_EmitterSetOwners.count) return nullptr;
        if (m_BoundResources.pItems != nullptr && m_BoundResources.pItems[index] != nullptr) {
            return static_cast<const EmitterSetOwner*>(m_BoundResources.pItems[index]);
        }
        return m_EmitterSetOwners.pItems != nullptr ? m_EmitterSetOwners.pItems[index] : nullptr;
    }

    const ResourceArray<EmitterSetOwner*>& GetEmitterSetOwners() const { return m_EmitterSetOwners; }
    const ResourceArray<EmitterSetName>& GetEmitterSetNames() const { return m_NameViews; }
    const ResourceArray<void*>& GetBoundResources() const { return m_BoundResources; }
    u32 GetId() const { return m_Id; }
    bool IsReady() const { return m_IsReady; }

private:
    static constexpr s32 NameSize = 0x60;
    struct Name {
        char text[NameSize];
    };
    struct ShaderIndex {
        s32 file = 0;
        s32 shader = 0;
    };
    struct TextureIndex {
        u64 fileId = 0;
        s32 file = 0;
        s32 texture = 0;   // < 0: none
    };
    struct TextureFileEntry {
        u64 fileId = 0;
        TextureFile* pFile = nullptr;
    };
    using ShaderMap = std::unordered_map<u64, ShaderIndex>;

    /// The place of one of the engine's allocator-holding containers (0x18: the container, its allocator). Ours holds
    /// a host container, made with the resource. Engine code that walks the engine's container must not see it.
    template <typename T>
    class ContainerSlot {
    public:
        ContainerSlot() : m_pContainer(new T()) {}
        ~ContainerSlot() { delete m_pContainer; }
        ContainerSlot(const ContainerSlot&) = delete;
        ContainerSlot& operator=(const ContainerSlot&) = delete;

        T& operator*() { return *m_pContainer; }
        const T& operator*() const { return *m_pContainer; }
        T* operator->() { return m_pContainer; }
        const T* operator->() const { return m_pContainer; }

    private:
        T* m_pContainer;
        u64 m_Reserved08 = 0;
        void* m_pAllocator = nullptr;   // engine: the container's allocator
    };
    struct ReservedContainer {};

    bool InitNames(const ResourceData& data, Allocator& allocator);
    bool InitShaderFiles(const ResourceData& data, const ResourceLoadInfo& info);
    void InitTextures(const ResourceData& data, const ResourceLoadInfo& info);
    bool InitMeshes(const ResourceData& data, const ResourceLoadInfo& info, std::string_view name);
    bool InitEmitterSetOwners(const ResourceData& data, const ResourceLoadInfo& info, std::string_view name);

    static bool AddShaders(ShaderMap* pMap, const ResourceArray<ShaderFile*>& files);
    static const nn::gfx::Shader* Find(const ShaderMap& map, const ResourceArray<ShaderFile*>& files, u64 key);

    const ResourceData* m_pData = nullptr;
    ResourceArray<EmitterSetOwner*> m_EmitterSetOwners{};
    u32 m_ReferenceCount = 0;   // (?)
    u32 m_Id = 0;
    bool m_IsReady = false;
    u8 m_Unk31 = 0;
    ResourceArray<Name> m_Names{};
    ResourceArray<EmitterSetName> m_NameViews{};
    ResourceArray<void*> m_BoundResources{};   // by set; all null here
    ResourceArray<ShaderFile*> m_ShaderFiles{};
    ResourceArray<ShaderFile*> m_ComputeShaderFiles{};
    void* m_pShaderFileMemory = nullptr;
    u64 m_ShaderFileMemorySize = 0;
    void* m_pOwnerMemory = nullptr;
    u64 m_OwnerMemorySize = 0;
    ResourceArray<FileMesh> m_Meshes{};
    ResourceArray<void*> m_Unke8{};   // engine: objects with a virtual finalize, freed at release; never filled here
    ContainerSlot<ShaderMap> m_Shaders;
    ContainerSlot<ShaderMap> m_ComputeShaders;
    ContainerSlot<ReservedContainer> m_Unk130;   // engine: a vector of 0x20-byte entries (ShaderVariationRefInfo?)
    ContainerSlot<ReservedContainer> m_Unk148;   // engine: a map whose values own memory (ShaderVariationRefInfo?)
    ContainerSlot<std::vector<TextureFileEntry>> m_TextureFiles;
    ContainerSlot<std::unordered_map<u64, TextureIndex>> m_Textures;
    ContainerSlot<std::unordered_map<u64, Primitive*>> m_Primitives;

    friend struct ResourceLayoutAssert;
};

struct ResourceLayoutAssert {
    static_assert(NN_OFFSETOF(Resource, m_EmitterSetOwners) == 0x10);
    static_assert(NN_OFFSETOF(Resource, m_IsReady) == 0x30);
    static_assert(NN_OFFSETOF(Resource, m_Names) == 0x38);
    static_assert(NN_OFFSETOF(Resource, m_ShaderFiles) == 0x80);
    static_assert(NN_OFFSETOF(Resource, m_pShaderFileMemory) == 0xb0);
    static_assert(NN_OFFSETOF(Resource, m_Meshes) == 0xd0);
    static_assert(NN_OFFSETOF(Resource, m_Unke8) == 0xe8);
    static_assert(NN_OFFSETOF(Resource, m_Shaders) == 0x100);
    static_assert(NN_OFFSETOF(Resource, m_ComputeShaders) == 0x118);
    static_assert(NN_OFFSETOF(Resource, m_Unk130) == 0x130);
    static_assert(NN_OFFSETOF(Resource, m_Unk148) == 0x148);
    static_assert(NN_OFFSETOF(Resource, m_TextureFiles) == 0x160);
    static_assert(NN_OFFSETOF(Resource, m_Textures) == 0x178);
    static_assert(NN_OFFSETOF(Resource, m_Primitives) == 0x190);
};
static_assert(sizeof(Resource) == 0x1a8);

}  // namespace nn::vfx
