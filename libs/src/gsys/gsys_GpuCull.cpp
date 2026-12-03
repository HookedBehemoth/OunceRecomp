#include "gsys/gsys_GpuCull.h"

#include "agl/agl_UniformRing.h"

#include <cstring>

#include "agl/agl_DrawRecord.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_JobRecord.h"
#include "nvn/nvn_Procs.h"

namespace gsys {

namespace {

constexpr s32 kMaxExtraGroups = 2000;   // of groups that were not drawn this frame
constexpr u32 kGroupsPerDispatch = 1024;
constexpr usize kVirtual_Barrier = 0x58 / 8;

template <typename T>
T& GetObject(const void* pAddress) { return **static_cast<T* const*>(pAddress); }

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
    u8 storage[0x90] = {};   // +0xc0: a storage block
};
static_assert(NN_OFFSETOF(SceneBlocks, storage) == 0xc0);

agl::ShaderStorageBlock& GetStorage(u8 (&block)[0x90]) { return reinterpret_cast<agl::ShaderStorageBlock&>(block); }

/// The CPU cache's lines of the current copy are written back, and dropped
void FlushList(const agl::UniformBlock& block) {
    constexpr u64 kCacheLine = 0x40;
    auto* pPool = const_cast<agl::detail::MemoryPool*>(block.GetMemoryPool());
    if (pPool == nullptr) return;
    const nvn::Procs& nvn = nvn::GetProcs();
    const u64 offset = block.GetElementOffset(block.GetCurrentCopy(), 0);
    const u64 first = offset & ~(kCacheLine - 1);
    const u64 end = (offset + block.GetSize() + kCacheLine - 1) & ~(kCacheLine - 1);
    const auto isCached = [&] { return (nvn.MemoryPoolGetFlags(pPool) & nvn::MemoryPoolFlags_CpuCached) != 0; };
    if (isCached()) nvn.MemoryPoolFlushMappedRange(pPool, static_cast<s64>(first), end - first);
    if (isCached()) nvn.MemoryPoolInvalidateMappedRange(pPool, static_cast<s64>(first), end - first);
}

void BindUniforms(agl::DrawHolder& holder, const agl::ShaderProgram& program, const agl::UniformBlock& block, u32 slot) {
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(holder, block, program.GetUniformBlockLocation(slot), 0);
}

void BindStorage(agl::DrawHolder& holder, const agl::ShaderProgram& program, const agl::UniformBlock& block, u32 slot) {
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(holder, block, program.GetStorageBlockLocation(slot), 0);
}

}  // namespace

/// The number of groups in the list
u32 GpuCull::WriteList() {
    const engine::Calls& calls = engine::GetCalls();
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
        calls.lock_mutex(&group.mutex);
        const bool isDrawn = group.lastFrame == thisFrame;
        if (group.instanceCount >= 1 && (isDrawn || !isFull)) {
            if (!isDrawn) ++extra;
            const ListEntry entry = {group.first, group.second, group.instanceCount};
            std::memcpy(block.GetMemberData(0) + written * sizeof(ListEntry), &entry, sizeof(entry));
            ++written;
        }
        calls.unlock_mutex(&group.mutex);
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
    const Environment* pEnvironment = GetObject<World>(engine::GetAddresses().pWorld).pEnvironment;
    if (pEnvironment == nullptr || (pEnvironment->flags & Environment::Flag_GpuCull) == 0) return;

    const agl::ShaderProgramVariations& variations = *pProgram->pVariations;
    u32 index = 0;
    for (s32 i = 0; i < OptionCount; ++i) index += optionValues[i] * variations.GetOptionStride(static_cast<u32>(i));
    const agl::ShaderProgram& program = *variations.GetVariation(index);
    agl::record::BindProgram(holder, program);
    const u32 sizes[2] = {count, count / kGroupsPerDispatch + 1};
    BindUniforms(holder, program, agl::GetUniformRing().Allocate(sizes, sizeof(sizes)), 0);
    BindUniforms(holder, program, reinterpret_cast<const agl::UniformBlock&>(values), 1);
    JobEnvBlock& env = *reinterpret_cast<JobPass&>(*input.pView).pEnvs;
    if (__atomic_fetch_or(&env.written, 1u, __ATOMIC_ACQ_REL) == 0) input.pView->WriteEnvBlock(0);
    BindUniforms(holder, program, env.block, 2);
    BindStorage(holder, program, GetStorage(list), 0);
    BindStorage(holder, program, GetObject<agl::ShaderStorageBlock>(engine::GetAddresses().pSceneStorage), 1);
    BindStorage(holder, program, GetStorage(results), 2);
    BindStorage(holder, program, GetStorage(static_cast<SceneBlocks*>(pEnvironment->pSceneBlocks)->storage), 3);
    BindStorage(holder, program, GetStorage(counts), 4);
    agl::record::BindTexture(holder, program, 0, *input.pTextureA);
    agl::record::BindTexture(holder, program, 1, *input.pTextureB);
    nvn::GetProcs().CommandBufferDispatchCompute(holder.pCommands, static_cast<s32>(kGroupsX), 1, 1);
    const agl::ShaderStorageBlock::BarrierOption option = {0, kIndirect};
    engine::GetCalls().storage_block_barrier(engine::GetVirtual(results, kVirtual_Barrier), results, &holder, &option);
}

}  // namespace gsys
