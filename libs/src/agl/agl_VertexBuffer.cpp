#include "agl/agl_Draw.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_TextureData.h"
#include "engine/engine_Calls.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "sead/sead_Heap.h"
#include "nn/util/util_BitUtil.h"

#include <cstring>

namespace agl {

namespace {

/// NVN's pool flag of a pool the CPU writes through its cache
constexpr u32 PoolFlag_CpuCached = 1u << 2;
constexpr u64 CacheLine = 0x40;

/// The bytes of an index of each type (the engine's table)
constexpr u32 IndexSizes[] = {1, 2, 4};

/// The cache lines of a pool's bytes [offset, offset + size) flushed when the pool is CPU-cached
void FlushPoolRange(detail::MemoryPool* pPool, u64 offset, u64 size) {
    nn::gfx::ResourceBackend& backend = nn::gfx::GetResourceBackend();
    if ((backend.MemoryPoolGetFlags(pPool->GetNvnMemoryPool()) & PoolFlag_CpuCached) == 0) return;
    const u64 begin = nn::util::AlignDown(offset, CacheLine);
    const u64 end = nn::util::AlignUp(size + offset, CacheLine);
    backend.MemoryPoolFlushMappedRange(pPool->GetNvnMemoryPool(), static_cast<s64>(begin), end - begin);
}

}  // namespace

void VertexBuffer::ReleaseBuffer() {
    GetRenderManager().FinalizeBuffer(&buffer, RenderManager::ObjectKind_VertexBuffer);
    for (Element& element : elements) element.enabled = 0;
    memory.offset = 0;
    memory.pPool = nullptr;
    memory.pBlock = nullptr;
    stride = 0;
    vertexCount = 0;
    size = 0;
}

void VertexBuffer::Destruct() {
    pVirtuals = engine::pVertexBufferVirtuals;
    if (memory.pPool == nullptr) return;
    ReleaseBuffer();
}

// agl_vertex_buffer_setup
void VertexBuffer::SetUp(const GPUMemAddress& address, u64 newStride, u64 byteCount) {
    if (memory.pPool != nullptr) ReleaseBuffer();
    memory = address;
    stride = static_cast<u32>(newStride);
    // (the stride's low word decides; the division is the whole one)
    const bool hasStride = static_cast<u32>(newStride) != 0;
    const u64 wholeVertices = hasStride ? byteCount / newStride : 0;
    vertexCount = hasStride ? static_cast<u32>(wholeVertices) : 1;
    size = static_cast<s32>(hasStride ? wholeVertices * newStride : byteCount);
    NvnBufferBuilderObject builder = {};
    nn::gfx::GetResourceBackend().BufferBuilderFill(&builder, GetGraphicsDevice().pNvnDevice, memory.pPool->GetNvnMemoryPool(),
                                                    static_cast<s64>(memory.offset), static_cast<u32>(size));
    GetRenderManager().InitializeBuffer(&buffer, &builder, RenderManager::ObjectKind_VertexBuffer);
    if (memory.pPool != nullptr) FlushPoolRange(memory.pPool, memory.offset, static_cast<u32>(size));
}

// agl_vertex_buffer_flush_range
void VertexBuffer::FlushRange(u64 offset, u64 byteCount) const {
    if (memory.pPool == nullptr) return;
    FlushPoolRange(memory.pPool, memory.offset + offset, byteCount);
}

// agl_vertex_array_setup_states
void VertexArray::SetUpStates() {
    nn::gfx::ResourceBackend& backend = nn::gfx::GetResourceBackend();
    // (as byte offsets, the game's order of the address arithmetic)
    auto attributeState = [this](s32 i) {
        return reinterpret_cast<NvnVertexAttribStateObject*>(reinterpret_cast<u8*>(attributeStates) + i * static_cast<s32>(sizeof(NvnVertexAttribStateObject)));
    };
    auto streamState = [this](s32 i) {
        return reinterpret_cast<NvnVertexStreamStateObject*>(reinterpret_cast<u8*>(streamStates) + i * static_cast<s32>(sizeof(NvnVertexStreamStateObject)));
    };
    for (s32 i = 0; i < AttributeCount; ++i) {
        backend.VertexAttribStateSetDefaults(attributeState(i));
        backend.VertexStreamStateSetDefaults(streamState(i));
    }
    for (s32 i = 0; i < AttributeCount; ++i) {
        const Attribute& attribute = attributes[i];
        if (attribute.pBuffer == nullptr) continue;
        const VertexBuffer::Element& element = attribute.pBuffer->GetElement(attribute.element);
        backend.VertexAttribStateSetFormat(attributeState(i), element.format, static_cast<s64>(element.offset));
        backend.VertexAttribStateSetStreamIndex(attributeState(i), attribute.stream);
        if (attribute.pBuffer->GetElement(attribute.element).instanced == 1) {
            backend.VertexStreamStateSetDivisor(streamState(attribute.stream), 1);
        }
    }
    for (s32 i = 0; i < bufferCount; ++i) {
        const VertexBuffer* pBuffer = ppBuffers[i];
        if (pBuffer != nullptr) backend.VertexStreamStateSetStride(streamState(i), static_cast<s64>(pBuffer->stride));
    }
    flags |= Flag_StatesMade;
}

// agl_vertex_array_destruct
void VertexArray::Destruct() {
    pVirtuals = engine::pVertexArrayVirtuals;
    for (Attribute& attribute : attributes) attribute.pBuffer = nullptr;
    auto* const pList = const_cast<VertexBuffer**>(ppBuffers);
    if (bufferCount != 0) std::memset(pList, 0, static_cast<u64>(static_cast<s64>(bufferCount)) * sizeof(*pList));
    const u8 oldFlags = flags;
    flags = static_cast<u8>(oldFlags & ~Flag_StatesMade);
    if ((oldFlags & Flag_OwnsBuffers) == 0) return;
    if (pList != nullptr) {
        sead::FreeOnHeap(pList, nullptr);
        ppBuffers = nullptr;
        bufferCount = 0;
    }
    flags = 0;
}

void IndexStream::ReleaseBuffer() {
    GetRenderManager().FinalizeBuffer(&buffer, RenderManager::ObjectKind_IndexBuffer);
    memory.offset = 0;
    memory.pPool = nullptr;
    memory.pBlock = nullptr;
    indexCount = 0;
    indexSize = 0;
}

void IndexStream::Destruct() {
    pVirtuals = engine::pIndexStreamVirtuals;
    if (memory.pPool == nullptr) return;
    ReleaseBuffer();
}

void IndexStream::DestructAndDelete() {
    pVirtuals = engine::pIndexStreamVirtuals;
    if (memory.pPool != nullptr) GetRenderManager().FinalizeBuffer(&buffer, RenderManager::ObjectKind_IndexBuffer);
    DeleteObject(this, AllocationSize);
}

// agl_index_buffer_setup
void IndexStream::SetUp(const GPUMemAddress& address, u32 newIndexType, u32 count) {
    if (memory.pPool != nullptr) ReleaseBuffer();
    memory = address;
    indexCount = count;
    indexType = newIndexType;
    if (newIndexType < sizeof(IndexSizes) / sizeof(IndexSizes[0])) indexSize = IndexSizes[newIndexType];
    NvnBufferBuilderObject builder = {};
    nn::gfx::GetResourceBackend().BufferBuilderFill(&builder, GetGraphicsDevice().pNvnDevice, memory.pPool->GetNvnMemoryPool(),
                                                    static_cast<s64>(memory.offset), indexCount * indexSize);
    GetRenderManager().InitializeBuffer(&buffer, &builder, RenderManager::ObjectKind_IndexBuffer);
    if (memory.pPool != nullptr) FlushPoolRange(memory.pPool, memory.offset, indexSize * count);
}

// agl_index_stream_flush_range
void IndexStream::FlushRange(u32 first, u32 count) const {
    if (memory.pPool == nullptr) return;
    FlushPoolRange(memory.pPool, memory.offset + indexSize * first, indexSize * count);
}

void VertexBufferSet::Destruct() {
    memory.Destruct();
    array.Destruct();
    buffer.Destruct();
}

void IndexStreamSet::Destruct() {
    memory.Destruct();
    stream.Destruct();
}

namespace {

// A list's sets ended, the last first, its memory freed and the list emptied
template <typename T>
void FreeSets(sead::Buffer<T>& sets) {
    if (sets.mBuffer == nullptr) return;
    for (s32 i = sets.mSize - 1; i >= 0; --i) sets.mBuffer[i].Destruct();
    sead::FreeOnHeap(sets.mBuffer, nullptr);
    sets.mBuffer = nullptr;
    sets.mSize = 0;
}

}  // namespace

// agl_vertex_buffer_sets_free
void FreeVertexBufferSets(sead::Buffer<VertexBufferSet>* pSets) { FreeSets(*pSets); }

// agl_index_stream_sets_free
void FreeIndexStreamSets(sead::Buffer<IndexStreamSet>* pSets) { FreeSets(*pSets); }

}  // namespace agl
