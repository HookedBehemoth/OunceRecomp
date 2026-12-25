#include "agl/agl_DrawHolder.h"

#include <new>

#include "agl/agl_DrawContext.h"
#include "agl/agl_DriverQueues.h"
#include "agl/agl_DynamicTextureAllocator.h"
#include "agl/agl_GPUMemBlock.h"
#include "agl/agl_GraphicsSettings.h"
#include "agl/agl_LayerList.h"
#include "agl/agl_TextureFormat.h"
#include "agl/agl_TextureRegistry.h"
#include "engine/engine_Calls.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "nn/util/util_Memory.h"
#include "sead/sead_Heap.h"

// The render manager's making (agl_driver_mgr_dl): its blocks, storage classes, texture and sampler objects, the lists'
// command memory and the uses' records

namespace agl {

namespace {

// The blocks' one member: 16 vectors
constexpr u8 kTypeVec4 = 0x08;
constexpr u32 kSlotVectors = 16;

// The storage classes are found for 128x128 textures of each format but none, at each sample count (0: one sample)
constexpr u16 kProbeSize = 0x80;
constexpr u8 kSampleCounts[] = {0, 2, 4, 8};
constexpr u32 kFirstFormat = static_cast<u32>(TextureFormat::R8_Unorm);
constexpr u32 kClassFormats = static_cast<u32>(TextureFormat::EndDepth) - kFirstFormat;
constexpr u32 kStorageClassCount = kClassFormats * sizeof(kSampleCounts);
constexpr u32 kStorageClassListCapacity = 0x100;
constexpr s16 kNoStorageClass = -1;

// The lists' command memory: its kind (the attribute's meaning not found) and alignment; the copy list's size
// The uses' records: two halves of 0x10 bytes each a handle
constexpr u32 kUseMemoryKind = 1u << 5;
constexpr u32 kUseMemoryAlignment = 0x10;
constexpr s32 kUseMemoryCopies = 0x10;
constexpr u32 kUseHalves = 2;

/// The list's room for the capacity from the heap (sead's PtrArray::allocBuffer, f_8005e700): nothing for none or a full
/// heap
template <typename T>
void AllocateList(UnusedList<T>& list, s32 capacity, sead::Heap* pHeap) {
    if (capacity < 1) return;
    void* pMemory = detail::AllocHeapMemory(pHeap, static_cast<u64>(static_cast<u32>(capacity)) * sizeof(T*), 8);
    if (pMemory == nullptr) return;
    list.ppItems = static_cast<T**>(pMemory);
    list.count = 0;
    list.capacity = capacity;
}

/// A block of the game's class made with one member of 16 vectors, its memory one copy of one element
void MakeSlotBlock(UniformBlock& block, sead::Heap* pHeap) {
    block.DeclareOfGame(1, pHeap);
    block.AddMemberOfGame(kTypeVec4, kSlotVectors, 0, 1);
    block.AllocateMemoryOfGame(pHeap, 1, 1);
}

/// A vector of the block's member zero
void ClearSlotVector(const UniformBlock& block, u32 index) {
    // (the engine asks the element's size here, for element 0, and drops it)
    const nn::util::Float4 zero = {};
    u8* pVector = block.GetMemberData(0) + index * block.GetMemberStride(0) * sizeof(u32);
    nn::util::CopyMemory(pVector, &zero, sizeof(zero));
}

/// The storage class of a 128x128 texture of the format
s16 FindStorageClass(nn::gfx::ResourceBackend& gfx, u32 format, u8 samples, u16 type, DynamicTextureShapeFlag flags) {
    DynamicTextureShape shape;
    shape.width = kProbeSize;
    shape.height = kProbeSize;
    shape.depth = 1;
    shape.nvnFormat = static_cast<u16>(engine::pNvnFormats[format]);
    shape.samples = samples;
    shape.levels = 1;
    shape.type = type;
    for (s32 i = 0; i < 4; ++i) shape.swizzle[i] = static_cast<u8>(s_FormatSwizzles[format].components[i]);
    shape.flags = flags;
    NvnTextureBuilderObject builder;
    FillTextureBuilder(shape, &builder);
    return static_cast<s16>(gfx.TextureBuilderGetStorageClass(&builder));
}

/// The class added to the list unless it is there or is none (the first one added whatever it is)
void AddStorageClass(RenderManager& manager, s16 storageClass) {
    const s32 count = manager.storageClassListCount;
    const u32 capacity = manager.storageClassListCapacity;
    if (count >= 1) {
        if (storageClass == kNoStorageClass) return;
        for (s32 i = 0; i < count; ++i) {
            if (manager.pStorageClassList[static_cast<u32>(i) < capacity ? i : 0] == storageClass) return;
        }
    }
    manager.storageClassListCount = count + 1;
    manager.pStorageClassList[static_cast<u32>(count) < capacity ? count : 0] = storageClass;
}

}  // namespace

SamplerDesc SamplerDesc::MakeDefault() {
    SamplerDesc desc;
    desc.borderColor[3] = 1.0f;
    desc.maxLod = 15.0f;
    desc.magFilter = nn::util::ToUnderlying(nn::gfx::MagFilter::Linear);
    desc.minFilter = 1;   // (linear)
    desc.mipFilter = 2;   // (between levels)
    for (u8& wrap : desc.wrap) wrap = nn::util::ToUnderlying(nn::gfx::WrapMode::ClampToEdge);
    desc.maxAnisotropy = 1;
    desc.compareFunc = nn::util::ToUnderlying(nn::gfx::CompareFunc::Never);
    return desc;
}

// agl_rm_samplers_alloc
void RegisteredSamplerArray::Allocate(s32 newCount, sead::Heap* pHeap) {
    if (newCount <= 0) return;
    void* const pMemory = detail::AllocHeapMemory(pHeap, sizeof(RegisteredSampler) * static_cast<u64>(newCount), 8);
    if (pMemory == nullptr) return;
    auto* const pNew = static_cast<RegisteredSampler*>(pMemory);
    for (s32 i = 0; i < newCount; ++i) {
        // (the sampler's room is left as the heap gave it)
        RegisteredSampler& sampler = pNew[i];
        sampler.desc = SamplerDesc::MakeDefault();
        sampler.pName = nullptr;
        sampler.lastFrame = 0;
        sampler.hash = 0;
        sampler.references = 0;
        sampler.flags = 0;
    }
    count = static_cast<u32>(newCount);
    pItems = pNew;
}

void RenderManager::Initialize(const RenderManagerArg& arg, sead::Heap* pHeap, sead::Heap* pTimestampHeap) {
    pOwnList = new (detail::AllocHeapMemory(pHeap, sizeof(lyr::OwnControlList), 8)) lyr::OwnControlList();

    auto* pSlot = static_cast<UniformBlock*>(detail::AllocHeapMemory(pHeap, sizeof(UniformBlock), 8));
    pSlot->ConstructOfGame();
    pSlotBlock = pSlot;
    MakeSlotBlock(*pSlot, pHeap);
    auto* pDefault = static_cast<ShaderStorageBlock*>(detail::AllocHeapMemory(pHeap, sizeof(ShaderStorageBlock), 8));
    pDefault->ConstructOfGame();
    pDefaultBlock = pDefault;
    MakeSlotBlock(*pDefault, pHeap);
    for (u32 i = 0; i < kSlotVectors; ++i) {
        ClearSlotVector(*pSlotBlock, i);
        ClearSlotVector(*pDefaultBlock, i);
    }
    pSlotBlock->FlushElement(0);
    pDefaultBlock->FlushElement(0);

    // the storage classes: plain, compressible, and linear for one sample of a format not block compressed
    if (void* pMemory = pHeap->TryAlloc(sizeof(TextureStorageClasses) * kStorageClassCount, 8)) {
        pStorageClasses = static_cast<TextureStorageClasses*>(pMemory);
        storageClassCount = kStorageClassCount;
    }
    auto* const pClasses = const_cast<TextureStorageClasses*>(pStorageClasses);
    if (void* pMemory = pHeap->TryAlloc(sizeof(s16) * kStorageClassListCapacity, 8)) {
        pStorageClassList = static_cast<s16*>(pMemory);
        storageClassListCapacity = kStorageClassListCapacity;
    }
    storageClassListCount = 0;
    nn::gfx::ResourceBackend& gfx = nn::gfx::GetResourceBackend();
    for (u32 s = 0; s < sizeof(kSampleCounts); ++s) {
        const u8 samples = kSampleCounts[s];
        const u16 type = s == 0 ? DynamicTextureShape::Type_2d : DynamicTextureShape::Type_2dMultisample;
        for (u32 i = 0; i < kClassFormats; ++i) {
            const u32 index = s * kClassFormats + i;
            const u32 format = kFirstFormat + i;
            TextureStorageClasses& classes = pClasses[index < storageClassCount ? index : 0u];
            classes.linear = kNoStorageClass;
            classes.plain = kNoStorageClass;
            classes.compressible = kNoStorageClass;
            classes.plain = FindStorageClass(gfx, format, samples, type, DynamicTextureShapeFlag::None);
            classes.compressible = FindStorageClass(gfx, format, samples, type, DynamicTextureShapeFlag::Compressible);
            if (s == 0 && (s_TextureFormatInfos[format].isBlockCompressed & 1) == 0) {
                classes.linear = FindStorageClass(gfx, format, samples, DynamicTextureShape::Type_2d,
                                                  DynamicTextureShapeFlag::Linear);
            }
        }
    }
    for (s32 i = 0; i < static_cast<s32>(storageClassListCapacity); ++i) pStorageClassList[i] = kNoStorageClass;
    for (u32 i = 0; i < storageClassCount; ++i) {
        const TextureStorageClasses& classes = pStorageClasses[i];
        AddStorageClass(*this, classes.plain);
        AddStorageClass(*this, classes.compressible);
        AddStorageClass(*this, classes.linear);
    }

    GetImmediateList().pName = "TemporaryDisplayList";

    // the samplers and textures from the device's next ids on
    GraphicsDevice& device = GetGraphicsDevice();
    firstSamplerId = static_cast<u16>(__atomic_fetch_add(&device.nextSamplerId, 1, __ATOMIC_SEQ_CST));
    samplers.Allocate(device.samplerCount - firstSamplerId, pHeap);
    AllocateList(sortedSamplers, static_cast<s32>(samplers.count), pHeap);
    firstTextureId = static_cast<u16>(__atomic_fetch_add(&device.nextTextureId, 1, __ATOMIC_SEQ_CST));
    // (the largest power of two at most the textures left)
    u32 textures = static_cast<u32>(device.textureCount - firstTextureId);
    textures |= textures >> 1;
    textures |= textures >> 2;
    textures |= textures >> 4;
    textures |= textures >> 8;
    textures |= textures >> 16;
    textures = (textures + 1) >> 1;
    if (textures != 0) {
        if (void* pMemory = pHeap->TryAlloc(sizeof(RegisteredTexture) * textures, 8)) {
            pTextures = static_cast<RegisteredTexture*>(pMemory);
            for (u32 i = 0; i < textures; ++i) {
                RegisteredTexture& texture = pTextures[i];
                texture.references = 0;
                texture.flags = 0;
                texture.pName = nullptr;
                texture.pHandle = nullptr;
                texture.pNvnTexture = nullptr;
            }
            textureCount = textures;
        }
    }
    for (u32 i = 0; i < textureCount; ++i) pTextures[i].references = -1;
    AllocateList(releasedTextures[0], static_cast<s32>(textureCount), pHeap);
    AllocateList(releasedTextures[1], static_cast<s32>(textureCount), pHeap);

    // the handles, and an object each
    const u32 handles = arg.texturesPerHandle != 0 ? textureCount / arg.texturesPerHandle : 0u;
    if (static_cast<s32>(handles) > 0) {
        if (void* pMemory = pHeap->TryAlloc(sizeof(TextureHandle) * handles, 8)) {
            pHandles = static_cast<TextureHandle*>(pMemory);
            for (u32 i = 0; i < handles; ++i) pHandles[i].pObject = nullptr;
            handleCount = handles;
        }
    }
    AllocateList(unusedHandles, static_cast<s32>(handleCount), pHeap);
    if (handleCount != 0) {
        for (u32 i = 0; i < handleCount; ++i) unusedHandles.Add(&pHandles[i]);
        if (static_cast<s32>(handleCount) > 0) {
            if (void* pMemory = pHeap->TryAlloc(sizeof(TextureObject) * handleCount, 8)) {
                pObjects = static_cast<TextureObject*>(pMemory);
                for (u32 i = 0; i < handleCount; ++i) {
                    pObjects[i].references = 0;
                    pObjects[i].useIndex = 0;
                }
                objectCount = handleCount;
            }
        }
    }
    AllocateList(unusedObjects, static_cast<s32>(objectCount), pHeap);
    for (u32 i = 0; i < objectCount; ++i) {
        TextureObject& object = pObjects[i];
        object.references = 0;
        object.useIndex = static_cast<u16>(i);
        unusedObjects.Add(&object);
    }

    pCopyList = new (detail::AllocHeapMemory(pHeap, sizeof(lyr::CopyList), 8)) lyr::CopyList();
    pCopyList->pName = "CopyDisplayList";
    pCopyList->flags = pCopyList->flags | lyr::CommandListFlag::Submitted;

    // the uses' records, zero, and the buffer over them
    GPUMemBlockDesc useDesc;
    useDesc.size = static_cast<u64>(static_cast<s64>(static_cast<s32>(handleCount)) * kUseHalves);
    useDesc.pHeap = pHeap;
    useDesc.alignment = kUseMemoryAlignment;
    useDesc.kind = kUseMemoryKind;
    useDesc.pName = "agl::driver::GraphicsDriverMgr(Condition)";
    AllocGPUMemBlockOfKind(useMemory, useDesc, kUseMemoryCopies);
    detail::MemoryPool* pUsePool = useMemory.GetMemoryPool();
    const u64 useOffset = useMemory.GetMemoryPoolOffset();
    u8* pUseCpu = pUsePool != nullptr ? static_cast<u8*>(pUsePool->GetCpuAddress()) : nullptr;
    nn::util::FillMemory(pUseCpu != nullptr ? pUseCpu + useOffset : nullptr, 0, useMemory.GetSize());
    const GPUMemAddress useAddressInPool(useOffset, pUsePool != nullptr ? pUsePool->GetSerial() : 0u, pUsePool,
                                         &useMemory);
    useAddressInPool.FlushCpuCache(useMemory.GetSize());
    NvnBufferBuilderObject builder = {};
    gfx.BufferBuilderFill(&builder, device.pNvnDevice, pUsePool != nullptr ? pUsePool->GetNvnMemoryPool() : nullptr,
                          static_cast<s64>(useOffset), useMemory.GetSize());
    gfx.BufferInitialize(&useBuffer, &builder);
    useAddress = gfx.BufferGetAddress(&useBuffer);

    driverQueues.Initialize(arg, pHeap, pTimestampHeap);
}

}  // namespace agl
