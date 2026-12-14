#include "agl/agl_TextureTexels.h"

#include <cstring>

#include "agl/agl_ComputeList.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_DynamicTextureAllocator.h"
#include "agl/agl_LayerList.h"
#include "engine/engine_System.h"
#include "nn/gfx/gfx_Buffer.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_MemoryPool.h"
#include "nn/gfx/gfx_Texture.h"
#include "nn/os/os_Mutex.h"
#include "nn/util/util_MinMax.h"
#include "nn/mem/mem_AlignedAllocate.h"

namespace agl {

extern "C" const TextureFormatInfo hr_pFormatInfos[];

namespace {

constexpr u64 kPageSize = 0x1000;
// The jobs' kind of the copies: one submitted and waited for at once, which may have a queue of its own
constexpr u8 kCopyJobKind = DrawHolder::Job_WaitedB;
// The staging pool: the CPU caches it, the GPU copies into or from it
constexpr nn::gfx::NvnMemoryPoolFlags kStagingPoolFlags =
    nn::gfx::NvnMemoryPoolFlags::CpuCached | nn::gfx::NvnMemoryPoolFlags::GpuCached;

/// The room the copies give a view on their stack
union alignas(8) NvnTextureView {
    u8 bytes[0x30];
    NvnTextureViewObject object;
};
/// The room the copy gives its staging pool's builder and then its buffer's, on its stack
union NvnBuilder {
    u8 bytes[0x100];
    NvnMemoryPoolBuilderObject pool;
    NvnBufferBuilderObject buffer;
};

// (AArch64's sdiv: a division by 0 gives 0)
s32 Divide(s32 value, s32 divisor) { return divisor != 0 ? value / divisor : 0; }


nn::gfx::CopyRegion ToCopyRegion(const TexelRegion& region) {
    nn::gfx::CopyRegion copy;
    copy.xoffset = region.x;
    copy.yoffset = region.y;
    copy.zoffset = region.z;
    copy.width = region.width;
    copy.height = region.height;
    copy.depth = region.depth;
    return copy;
}

// A view of the region's level only
void SetUpView(NvnTextureView& view, const TexelRegion& region) {
    nn::gfx::TextureView::SetDefaults(&view.object);
    nn::gfx::TextureView::SetLevels(&view.object, region.level, 1);
}

const NvnTextureObject* GetNvnTexture(const TextureData& texture) {
    return GetRenderManager().GetTexture(texture.textureId).pNvnTexture;
}

// A buffer of its own for one copy: a pool over scratch memory, the buffer over all of it
struct StagingBuffer {
    u64 poolSize = 0;
    void* pMemory = nullptr;
    NvnMemoryPoolObject pool;
    NvnBufferObject buffer = {};

    void Make(u64 size, const char* pMaker) {
        const nn::mem::AlignedAllocation storage = nn::mem::AlignedAllocate(*s_pScratchHeap, size, kPageSize);
        poolSize = storage.size;
        pMemory = storage.pMemory;
        RenderManager& manager = GetRenderManager();
        NvnDeviceObject* pNvnDevice = GetGraphicsDevice().pNvnDevice;
        nn::gfx::ResourceBackend& gfx = nn::gfx::GetResourceBackend();
        NvnBuilder builder;
        gfx.MemoryPoolBuilderFill(&builder.pool, pNvnDevice, pMemory, poolSize, kStagingPoolFlags);
        engine::BeginPoolRole(engine::PoolRole::Shared, pMaker);
        manager.InitializePool(&pool, &builder.pool);
        engine::EndPoolRole();
        gfx.BufferBuilderFill(&builder.buffer, pNvnDevice, &pool, 0, poolSize);
        manager.InitializeBuffer(&buffer, &builder.buffer, RenderManager::ObjectKind_CopyBuffer);
    }

    // (the buffer stays counted: the engine finalizes it without its count)
    void Release() {
        nn::gfx::Buffer::Finalize(&buffer);
        nn::gfx::MemoryPool::Finalize(&pool);
        s_pScratchHeap->Free(pMemory);
    }
};

// The holder records a list submitted and waited for at once: the copy list, when the copy may take it and there is
// one (under its lock), else the immediate list (gfx_immediate_context_begin). The copy list, or null
lyr::CommandList* BeginCopyList(DrawHolder& holder, bool mayTakeCopyList) {
    RenderManager& manager = GetRenderManager();
    lyr::CommandList* pCopyList = nullptr;
    holder.jobKind = kCopyJobKind;
    if (mayTakeCopyList) {
        pCopyList = manager.pCopyList;
        if (pCopyList != nullptr) {
            nn::os::LockMutex(&manager.copyListMutex);
            holder.SetList(pCopyList);
            engine::NameImmediateList();
            pCopyList->BeginImmediate(nullptr);
        }
    }
    if (pCopyList == nullptr) manager.BeginImmediate(holder);
    holder.SetRecordingMode(2);
    return pCopyList;
}

// It is submitted, waited for and ended (f_83a6d420, but the holder's destructor)
void EndCopyList(DrawHolder& holder, const lyr::CommandList* pCopyList) {
    holder.SetRecordingMode(0);
    GraphicsDevice& device = GetGraphicsDevice();
    if (holder.pCommands == device.pImmediateCommands) device.SignalPrimaryEvent();
    GetDriverQueues().Submit(holder, true, true);
    holder.EndImmediate(nullptr, nullptr, false);
    if (pCopyList != nullptr) nn::os::UnlockMutex(&GetRenderManager().copyListMutex);
}

// A copy may take the copy list where the jobs' copy kind has a queue, but for a depth format
bool MayTakeCopyList(const TextureData& texture) {
    return GetDriverQueues().queues[kCopyJobKind].pQueue != nullptr && !IsDepth(texture.format);
}

}  // namespace

void* ScratchHeap::Alloc(u64 size, s32 alignment) {
    void* pMemory = pHeap->TryAlloc(size, alignment);
    NotePeak();
    return pMemory;
}

s64 CalcTexelBytes(s32 width, s32 height, s32 depth, u32 format) {
    const TextureFormatInfo& info = hr_pFormatInfos[format];
    u32 count = static_cast<u32>(width) * static_cast<u32>(height);
    if (info.blockWidth != 0 || info.blockHeight != 0) {
        const s32 columns = Divide(width + info.blockWidth - 1, info.blockWidth);
        const s32 rows = Divide(height + info.blockHeight - 1, info.blockHeight);
        count = static_cast<u32>(rows) * static_cast<u32>(columns);
    }
    return static_cast<s32>(static_cast<u32>(depth) * info.texelBytes * count);
}

void ReadTexels(void* pOut, const TextureData& texture, const TexelRegion& region, s32 path) {
    const nn::gfx::CopyRegion copyRegion = ToCopyRegion(region);
    if (path == TexelPath_Direct) {
        NvnTextureView view;
        SetUpView(view, region);
        nn::gfx::Texture::InvalidateTexels(GetNvnTexture(texture), &view.object, &copyRegion);
        nn::gfx::Texture::ReadTexels(GetNvnTexture(texture), &view.object, &copyRegion, pOut);
        return;
    }
    if (path == TexelPath_CopyCoherent) texture.memory.FlushCpuCache(texture.shape.size);

    const s64 size = CalcTexelBytes(region.width, region.height, region.depth, static_cast<u32>(texture.format));
    NvnTextureView view;
    SetUpView(view, region);
    StagingBuffer staging;
    staging.Make(static_cast<u64>(size), "terrain_read_texels");
    const u64 address = nn::gfx::Buffer::GetAddress(&staging.buffer);
    {
        DrawHolder holder;
        const lyr::CommandList* pCopyList = BeginCopyList(holder, MayTakeCopyList(texture));
        nn::gfx::CommandBuffer(holder.pCommands)
            .CopyTextureToBuffer(GetNvnTexture(texture), &view.object, &copyRegion, address, 0);
        EndCopyList(holder, pCopyList);
    }
    nn::gfx::Buffer::InvalidateMappedRange(&staging.buffer, 0, staging.poolSize);
    std::memcpy(pOut, nn::gfx::Buffer::Map(&staging.buffer), static_cast<usize>(size));
    staging.Release();
}

void WriteTexels(const TextureData& texture, const TexelRegion& region, const void* pTexels, s32 path) {
    const nn::gfx::CopyRegion copyRegion = ToCopyRegion(region);
    if (path == TexelPath_Direct) {
        NvnTextureView view;
        SetUpView(view, region);
        nn::gfx::Texture::WriteTexels(GetNvnTexture(texture), &view.object, &copyRegion, pTexels);
        nn::gfx::Texture::FlushTexels(GetNvnTexture(texture), &view.object, &copyRegion);
        return;
    }

    const s64 size = CalcTexelBytes(region.width, region.height, region.depth, static_cast<u32>(texture.format));
    StagingBuffer staging;
    staging.Make(static_cast<u64>(size), "terrain_write_texels");
    const u64 address = nn::gfx::Buffer::GetAddress(&staging.buffer);
    std::memcpy(nn::gfx::Buffer::Map(&staging.buffer), pTexels, static_cast<usize>(size));
    nn::gfx::Buffer::FlushMappedRange(&staging.buffer, 0, staging.poolSize);
    {
        NvnTextureView view;
        SetUpView(view, region);
        DrawHolder holder;
        const lyr::CommandList* pCopyList = BeginCopyList(holder, MayTakeCopyList(texture));
        nn::gfx::CommandBuffer(holder.pCommands)
            .CopyBufferToTexture(address, GetNvnTexture(texture), &view.object, &copyRegion, 0);
        EndCopyList(holder, pCopyList);
    }
    staging.Release();
    if (path == TexelPath_CopyCoherent) texture.memory.InvalidateCpuCache(texture.shape.size);
}

void WriteLevelTexels(const void* /*pUnused*/, const TextureData& texture, const void* pTexels, u32 level) {
    const DynamicTextureShape& shape = texture.shape;
    const u32 shift = level & 31;   // (a 32-bit shift: the level's low five bits)
    nn::gfx::CopyRegion region;
    region.xoffset = 0;
    region.yoffset = 0;
    region.zoffset = 0;
    region.width = static_cast<s32>(nn::util::Max(1u, static_cast<u32>(shape.width) >> shift));
    // a 1D array's rows are its layers: all of them at every level
    const u32 rows = shape.type == DynamicTextureShape::Type_1dArray ? shape.height : 1u;
    region.height = static_cast<s32>(nn::util::Max(rows, static_cast<u32>(shape.height) >> shift));
    u32 depth = 1;
    if (shape.type == DynamicTextureShape::Type_Cube || shape.type == DynamicTextureShape::Type_CubeArray ||
        shape.type == DynamicTextureShape::Type_2dArray) {
        // the layers, at every level
        depth = nn::util::Max(static_cast<u32>(shape.depth), static_cast<u32>(shape.depth) >> shift);
    } else if (shape.type == DynamicTextureShape::Type_3d) {
        depth = nn::util::Max(1u, static_cast<u32>(shape.depth) >> shift);
    }
    region.depth = static_cast<s32>(depth);
    NvnTextureView view;
    nn::gfx::TextureView::SetDefaults(&view.object);
    nn::gfx::TextureView::SetLevels(&view.object, static_cast<s32>(level), 1);
    nn::gfx::Texture::WriteTexels(GetNvnTexture(texture), &view.object, &region, pTexels);
    nn::gfx::Texture::FlushTexels(GetNvnTexture(texture), &view.object, &region);
}

namespace {

/// The region lies inside its level of the texture: its columns inside the level's width, its rows inside the level's
/// height (a 1D array's rows are its layers: all of them at every level)
bool IsInsideLevel(const TextureData& texture, const TexelLevelRegion& region) {
    const u32 shift = static_cast<u32>(region.level) & 31;   // (a 32-bit shift: the level's low five bits)
    const u32 width = nn::util::Max(static_cast<u32>(texture.shape.width) >> shift, 1u);
    if (static_cast<u32>(region.width + region.x) > width) return false;
    const u32 rows = texture.shape.type == DynamicTextureShape::Type_1dArray ? texture.shape.height : 1u;
    const u32 height = nn::util::Max(rows, static_cast<u32>(texture.shape.height) >> shift);
    return static_cast<u32>(region.height + region.y) <= height;
}

nn::gfx::CopyRegion ToCopyRegion(const TexelLevelRegion& region) {
    nn::gfx::CopyRegion copy;
    copy.xoffset = region.x;
    copy.yoffset = region.y;
    copy.zoffset = region.z;
    copy.width = region.width;
    copy.height = region.height;
    copy.depth = region.depth;
    return copy;
}

}  // namespace

bool CopyRegionByCpu(const TextureData& texture, const TexelLevelRegion& region, const TextureData* pSource,
                     const TexelLevelRegion& sourceRegion, void* pBuffer, u64 bufferSize) {
    // The NVN texture flags of textures the CPU cannot read or write
    constexpr nn::gfx::NvnTextureFlags kNotByCpuFlags =
        nn::gfx::NvnTextureFlags::Compressible | nn::gfx::NvnTextureFlags::AdaptiveZcull |
        nn::gfx::NvnTextureFlags::ZcullSupportStencil |
        static_cast<nn::gfx::NvnTextureFlags>(0x1000); // (a bit NVN's header has no name for)
    if (pSource == nullptr || pBuffer == nullptr || bufferSize == 0) return false;
    if (sourceRegion.width != region.width || sourceRegion.height != region.height) return false;
    if (sourceRegion.depth < 1 || region.depth < 1) return false;
    const TextureData& source = *pSource;
    if (source.format != texture.format) return false;

    const TextureFormatInfo& info = hr_pFormatInfos[static_cast<u8>(source.format)];
    const u32 blockHeight = info.blockHeight;
    if ((info.isBlockCompressed & 1) == 0) return false;
    if (static_cast<u32>(info.blockWidth) * blockHeight < info.texelBytes) return false;
    if (!IsInsideLevel(source, sourceRegion) || !IsInsideLevel(texture, region)) return false;
    const u32 bufferRows = static_cast<u32>(bufferSize / static_cast<u64>(static_cast<s64>(sourceRegion.width)));
    if (static_cast<s32>(bufferRows) < static_cast<s32>(blockHeight)) return false;

    const NvnTextureObject* pSourceNvn = GetNvnTexture(source);
    const NvnTextureObject* pNvn = GetNvnTexture(texture);
    if (NN_UTIL_HAS_ANY(nn::gfx::Texture::GetFlags(pSourceNvn), kNotByCpuFlags)) return false;
    if (NN_UTIL_HAS_ANY(nn::gfx::Texture::GetFlags(pNvn), kNotByCpuFlags)) return false;

    NvnTextureView sourceView;
    nn::gfx::TextureView::SetDefaults(&sourceView.object);
    nn::gfx::TextureView::SetLevels(&sourceView.object, sourceRegion.level, 1);
    NvnTextureView view;
    nn::gfx::TextureView::SetDefaults(&view.object);
    nn::gfx::TextureView::SetLevels(&view.object, region.level, 1);
    {
        const s32 chunkRows = static_cast<s32>((bufferRows / blockHeight) * blockHeight);
        for (s32 layer = 0; layer < sourceRegion.depth; layer++) {
            if (sourceRegion.height < 1) continue;
            for (s32 row = 0; row < sourceRegion.height;) {
                const s32 rows = row + chunkRows > sourceRegion.height ? sourceRegion.height - row : chunkRows;
                nn::gfx::CopyRegion copy;
                copy.xoffset = sourceRegion.x;
                copy.yoffset = sourceRegion.y + row;
                copy.zoffset = sourceRegion.z + layer;
                copy.width = sourceRegion.width;
                copy.height = rows;
                copy.depth = 1;
                nn::gfx::Texture::ReadTexels(pSourceNvn, &sourceView.object, &copy, pBuffer);
                copy.xoffset = region.x;
                copy.yoffset = region.y + row;
                copy.zoffset = region.z + layer;
                copy.width = region.width;
                copy.height = rows;
                copy.depth = 1;
                nn::gfx::Texture::WriteTexels(pNvn, &view.object, &copy, pBuffer);
                row += rows;
            }
        }
    }
    const nn::gfx::CopyRegion whole = ToCopyRegion(region);
    nn::gfx::Texture::FlushTexels(pNvn, &view.object, &whole);
    return true;
}

}  // namespace agl
