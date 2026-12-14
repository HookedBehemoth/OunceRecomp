#include "gsys/gsys_GpuCull.h"

#include "agl/agl_UniformRing.h"

#include <cstring>

#include "agl/agl_DrawRecord.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "nn/os/os_Mutex.h"
#include "gsys/gsys_JobRecord.h"
#include "nn/gfx/gfx_MemoryPool.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/util/util_BitUtil.h"

namespace gsys {

namespace {

constexpr s32 kMaxExtraGroups = 2000;   // of groups that were not drawn this frame
constexpr u32 kGroupsPerDispatch = 1024;

/// A group as the list has it
struct ListEntry {
    u64 first;
    u32 second;
    s32 instanceCount;
};
static_assert(sizeof(ListEntry) == 0x10);

struct Environment {
    static constexpr u8 Flag_GpuCull = 1u << 1;

    u8 reserved000[0xc00] = {};
    void* pSceneBlocks = nullptr;   // +0xc00
    u8 reservedc08[0xe20 - 0xc08] = {};
    u8 flags = 0;                   // +0xe20
};
static_assert(NN_OFFSETOF(Environment, pSceneBlocks) == 0xc00);
static_assert(NN_OFFSETOF(Environment, flags) == 0xe20);

struct World {
    u8 reserved000[0x1e8] = {};
    const Environment* pEnvironment = nullptr;   // +0x1e8
};
static_assert(NN_OFFSETOF(World, pEnvironment) == 0x1e8);

/// Blocks of the scene (their first part)
struct SceneBlocks {
    u8 reserved00[0xc0] = {};
    agl::ShaderStorageBlock storage;   // +0xc0: a storage block
};
static_assert(NN_OFFSETOF(SceneBlocks, storage) == 0xc0);

agl::ShaderStorageBlock& GetStorage(agl::ShaderStorageBlock& block) { return block; }

/// The CPU cache's lines of the current copy are written back, and dropped
void FlushList(const agl::UniformBlock& block) {
    constexpr u64 kCacheLine = 0x40;
    agl::detail::MemoryPool* pPool = block.GetMemoryPool();
    if (pPool == nullptr) return;
    const u64 offset = block.GetElementOffset(block.GetCurrentCopy(), 0);
    const u64 first = nn::util::AlignDown(offset, kCacheLine);
    const u64 end = nn::util::AlignUp(offset + block.GetSize(), kCacheLine);
    const auto isCached = [&] { return NN_UTIL_HAS_ANY(nn::gfx::MemoryPool::GetFlags(pPool->GetNvnMemoryPool()), nn::gfx::NvnMemoryPoolFlags::CpuCached); };
    if (isCached()) nn::gfx::MemoryPool::FlushMappedRange(pPool->GetNvnMemoryPool(), static_cast<s64>(first), end - first);
    if (isCached()) nn::gfx::MemoryPool::InvalidateMappedRange(pPool->GetNvnMemoryPool(), static_cast<s64>(first), end - first);
}

void BindUniforms(agl::DrawHolder& holder, const agl::ShaderProgram& program, const agl::UniformBlock& block, u32 slot) {
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(block, holder, program.GetUniformBlockLocation(slot), 0);
}

void BindStorage(agl::DrawHolder& holder, const agl::ShaderProgram& program, const agl::UniformBlock& block, u32 slot) {
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(block, holder, program.GetStorageBlockLocation(slot), 0);
}

}  // namespace

/// The number of groups in the list
u32 GpuCull::WriteList() {
    agl::ShaderStorageBlock& block = GetStorage(list);
    block.SetCurrentCopy(block.GetNextCopy());
    const s64 thisFrame = __atomic_fetch_add(&frame, 1, __ATOMIC_RELAXED);
    const s32 begin = cursor;
    u32 written = 0;
    s32 extra = 0;
    bool isFull = false;
    for (s32 i = 0; i < groupCount; ++i) {
        const s32 index = (begin + i) % groupCount;
        if (extra >= kMaxExtraGroups) {
            cursor = index;
            isFull = true;
        }
        Group& group = pGroups[static_cast<u32>(index) < static_cast<u32>(groupCount) ? index : 0];
        nn::os::LockMutex(&group.mutex);
        const bool isDrawn = group.lastFrame == thisFrame;
        if (group.instanceCount >= 1 && (isDrawn || !isFull)) {
            if (!isDrawn) ++extra;
            const ListEntry entry = {group.first, group.second, group.instanceCount};
            std::memcpy(block.GetMemberData(0) + written * sizeof(ListEntry), &entry, sizeof(entry));
            ++written;
        }
        nn::os::UnlockMutex(&group.mutex);
    }
    return written;
}

void GpuCull::Dispatch(agl::DrawHolder& holder, const Input& input) {
    constexpr u32 kGroupsX = 8;
    constexpr u32 kIndirect = 2;
    if (isOn != 1) return;
    const u32 count = WriteList();
    if (count == 0) return;
    FlushList(GetStorage(list));
    const Environment* pEnvironment = static_cast<World*>(hr_pWorld)->pEnvironment;
    if (pEnvironment == nullptr || (pEnvironment->flags & Environment::Flag_GpuCull) == 0) return;

    const agl::ShaderProgramVariations& variations = *pProgram->pVariations;
    u32 index = 0;
    for (s32 i = 0; i < OptionCount; ++i) index += optionValues[i] * variations.GetOptionStride(static_cast<u32>(i));
    const agl::ShaderProgram& program = *variations.GetVariation(index);
    agl::record::BindProgram(program, holder);
    const u32 sizes[2] = {count, count / kGroupsPerDispatch + 1};
    BindUniforms(holder, program, agl::GetUniformRing().Allocate(sizes, sizeof(sizes)), 0);
    BindUniforms(holder, program, values, 1);
    EnvUniformBlock& env = input.pView->envBlocks[0];
    if (__atomic_fetch_or(&env.writeClaimed, 1u, __ATOMIC_ACQ_REL) == 0) input.pView->WriteEnvBlock(0);
    BindUniforms(holder, program, env.block, 2);
    BindStorage(holder, program, GetStorage(list), 0);
    BindStorage(holder, program, *static_cast<agl::ShaderStorageBlock*>(hr_pSceneStorage), 1);
    BindStorage(holder, program, GetStorage(results), 2);
    BindStorage(holder, program, GetStorage(static_cast<SceneBlocks*>(pEnvironment->pSceneBlocks)->storage), 3);
    BindStorage(holder, program, GetStorage(counts), 4);
    agl::record::BindTexture(program, holder, 0, *input.pTextureA);
    agl::record::BindTexture(program, holder, 1, *input.pTextureB);
    nn::gfx::CommandBuffer(holder.pCommands).Dispatch(static_cast<s32>(kGroupsX), 1, 1);
    const agl::ShaderStorageBlock::BarrierOption option = {0, kIndirect};
    agl::record::Barrier(GetStorage(results), holder, option);
}

}  // namespace gsys
