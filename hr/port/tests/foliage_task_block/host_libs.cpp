// gsys::FoliageUnitRecord's CreateTaskBlocks and Fill (gsys_FoliageTaskBlock.cpp, with the layout, first contents and
// fill of gsys_Foliage.cpp) against the engine's cull_task_block_create and cull_task_block_fill (emu.py): the record,
// its lists, every block's size, counts, members and bytes, the header's address and the calls.
// Build and run: LIBS=1 hr/port/tests/run.sh foliage_task_block [seed]
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

#include "gsys/gsys_Foliage.h"
#include "sead/sead_Delegate1.h"
#include "gsys/gsys_Env.h"

// (the test never writes the environment block)
void gsys::RmViewRecord::WriteEnvBlock(s32) { std::abort(); }

namespace {
std::FILE* f;
void rd(void* p, size_t s) { if (s && std::fread(p, s, 1, f) != 1) std::exit(2); }
std::vector<std::unique_ptr<u64[]>> g_memory;
u32 g_destroyed, g_released;
const u8* g_file;
void* take(usize size) {
    g_memory.push_back(std::make_unique<u64[]>(size / 8 + 1));
    return g_memory.back().get();
}
}  // namespace

void* gsys::AllocateFromHeap(sead::Heap*, usize size, usize) { return take(size); }
void* operator new(std::size_t size, sead::Heap*, s32) { return take(size); }
void* operator new[](std::size_t size, sead::Heap*, s32, const std::nothrow_t&) noexcept { return take(size); }
void agl::UniformBlock::AllocateMemory(sead::Heap*, s32, s32) {
    void* p = take(GetSize());
    SetCpuAddress(p);
    SetBaseAddress(reinterpret_cast<u64>(p) + 0x77000000);
}
void gsys::FoliageUnitRecord::DestroyTaskBlocks() { g_destroyed++; }
const u8* gsys::WaitResourceFile(ResourceLoadHandle&) { return g_file; }
void gsys::ReleaseResourceLoad(ResourceLoadHandle&) { g_released++; }
// (no block has a memory pool)
namespace gsys {
u32 GetMemoryPoolFlags(const agl::detail::MemoryPool&) { std::abort(); }
void FlushMappedRange(const agl::detail::MemoryPool&, u64, u64) { std::abort(); }
}  // namespace gsys

// The engine's block against libs': empty when they are the same, else what differs
const char* check(const agl::ShaderStorageBlock& block, const agl::ShaderStorageBlock* pTarget) {
    u32 size, alignment, count, same;
    struct { u16 elements; u8 copies, flags; } c;
    rd(&size, 4), rd(&c, 4), rd(&alignment, 4), rd(&count, 4);
    std::vector<agl::UniformBlockMember> members(count);
    rd(members.data(), count * sizeof members[0]);
    rd(&same, 4);
    std::vector<u8> want(size);
    rd(want.data(), size);
    if (block.GetSize() != size) return "size";
    if (block.GetElementCount() != c.elements || block.GetCopies() != c.copies || block.GetLayoutFlags() != c.flags) return "counts";
    if (block.GetStorageAlignment() != alignment) return "alignment";
    if (block.GetLayout()->memberCount != count || block.GetLayout()->memberCapacity != count) return "member count";
    if (std::memcmp(block.GetLayout()->pMembers, members.data(), count * sizeof members[0]) != 0) return "members";
    std::vector<u8> got(block.GetCpuAddress(), block.GetCpuAddress() + size);
    if (pTarget != nullptr) {
        u64 address;
        std::memcpy(&address, got.data(), 8);
        if ((address == pTarget->GetBaseAddress()) != (same != 0)) return "address";
        std::memset(got.data(), 0, 8);
    }
    return got == want ? nullptr : "data";
}

int main(int argc, char** argv) {
    f = argc < 2 ? nullptr : std::fopen(argv[1], "rb");
    unsigned n, bad = 0, blocks = 0;
    if (!f) return 2;
    rd(&n, 4);
    auto manager = std::make_unique<gsys::VegetationManager>();
    for (unsigned c = 0; c < n; c++) {
        struct { u32 dynamic, kind; s32 unk14; u32 flags, hasFile, count, sWords, bBytes, fileSize; } in;
        rd(&in, sizeof in);
        std::vector<u8> file(in.fileSize);
        rd(file.data(), file.size());
        u32 cap;
        rd(&cap, 4);
        std::vector<gsys::FoliageParamIdSlot> slots(cap);
        rd(slots.data(), cap * sizeof slots[0]);
        struct { u32 destroyed, released; u8 record[0x20]; u32 headers, lists; } out;
        rd(&out, sizeof out);

        g_memory.clear(), g_destroyed = g_released = 0, g_file = in.hasFile ? file.data() : nullptr;
        manager->shootBranches.ids = manager->shootLeaves.ids = {};
        (in.kind == 0 ? manager->shootBranches.ids : manager->shootLeaves.ids) = gsys::FoliageParamIdMap{slots.data(), 0, cap};
        gsys::FoliageUnitRecord record;
        std::memcpy(&record.flags, &in.flags, 4);
        record.kind = in.kind, record.enabled = in.dynamic ? 0 : 1, record.unk14 = in.unk14;
        record.blockSetCount = record.currentIndex = record.unitCount = 7;
        gsys::ResourceLoadHandle handle;
        if (in.dynamic) record.CreateTaskBlocks(nullptr, in.count, static_cast<s32>(in.sWords), static_cast<s32>(in.bBytes));
        else record.Fill(handle, nullptr, *manager);

        const char* why = nullptr;
        if (std::memcmp(&record.flags, out.record, sizeof out.record) != 0) why = "record";
        if (g_destroyed != out.destroyed || g_released != out.released) why = "calls";
        if (record.headerCount != out.headers || record.listCount != out.lists) why = "set counts";
        for (u32 i = 0; i < out.lists; i++) {
            u32 list[4];
            rd(list, sizeof list);
            static const gsys::StorageBlockList kNoList;
            static const agl::ShaderStorageBlock kNoBlock;
            static const agl::UniformBlockLayout kNoLayout;
            const bool have = i < record.listCount && i < record.headerCount;
            const gsys::StorageBlockList& l = have ? record.pLists[i] : kNoList;
            if (l.unk08 != list[0] || l.bufferCount != list[1] || l.currentIndex != list[2] || l.blockCount != list[3]) why = "list";
            agl::ShaderStorageBlock none;
            none.SetLayout(&kNoLayout);
            const char* a = check(have ? l.pBlocks[0] : none, nullptr);
            const char* b = check(have ? record.pHeaders[i] : none, have ? l.pBlocks : &kNoBlock);
            if (a || b) why = a ? a : b;
            blocks += 2;
        }
        if (why && bad++ < 6) std::printf("case %u (dynamic %u, file %u, flags %u, unk14 %d): %s\n", c, in.dynamic, in.hasFile, in.flags, in.unk14, why);
    }
    std::printf("%u cases (%u blocks): %u differ\n", n, blocks, bad);
    return bad != 0;
}
