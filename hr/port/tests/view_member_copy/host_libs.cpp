// Compares gsys::CopyBlockMembers, UpdateViewPoolClocks and CopyViewClocks (libs/src/gsys/gsys_View.cpp) with the
// engine's copies from emu.py: each memcpy's addresses and size, exactly. The blocks' bases are addresses nothing is
// mapped at; memcpy is this file's and only logs.
// Build and run: LIBS=1 hr/port/tests/run.sh view_member_copy [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "agl/agl_DrawContext.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_View.h"

namespace {

struct Copy {
    uint64_t dst, src, size;
    bool operator==(const Copy&) const = default;
};
std::vector<Copy> g_copies;
bool g_run;

std::FILE* g_file;
void rd(void* p, size_t n) {
    if (std::fread(p, 1, n, g_file) != n) std::puts("short read"), std::exit(2);
}

/// A block whose alignment is the case's
struct CaseBlock final : agl::UniformBlock {
    u32 GetAlignment() const override { return alignment ? alignment : agl::kUniformBlockAlignment; }
    u32 alignment = 0;
};

}  // namespace

/// libc's memcpy in this program: logged, not done, while a case runs (the blocks' addresses are not mapped)
extern "C" void* memcpy(void* dst, const void* src, size_t size) {
    if (!g_run) return std::memmove(dst, src, size);
    g_run = false;
    g_copies.push_back({reinterpret_cast<uint64_t>(dst), reinterpret_cast<uint64_t>(src), size});
    g_run = true;
    return dst;
}

int main(int argc, char** argv) {
    g_file = argc > 1 ? std::fopen(argv[1], "rb") : nullptr;
    if (!g_file) return 2;
    uint32_t n, bad = 0;
    rd(&n, 4);
    for (uint32_t c = 0; c < n; c++) {
        struct {
            uint32_t kind;
            int32_t first, last, dstFirst;
            uint32_t srcCopy;
            int32_t srcElement;
            uint32_t dstCopy;
            int32_t dstElement, count;
            uint32_t view;
        } k;
        struct {
            uint64_t base, offset;
            uint32_t size, alignment, elements, copies, memory, layout;
        } in[3];
        agl::UniformBlockMember members[2][8];
        rd(&k, sizeof k), rd(in, sizeof in);
        for (auto& layout : members)
            for (auto& m : layout) {
                uint32_t words;
                rd(&m.count, 4), rd(&m.offset, 4), rd(&words, 4);
                m.elementWords = static_cast<u16>(words);
            }
        uint32_t copies;
        rd(&copies, 4);
        std::vector<Copy> want(copies);
        if (copies) rd(want.data(), copies * sizeof(Copy));

        const agl::UniformBlockLayout layouts[2] = {{members[0]}, {members[1]}};
        agl::detail::MemoryPool pools[3];
        agl::GPUMemBlockBase memory[3];
        CaseBlock blocks[3];
        // (the views' blocks cannot be of another class: a case with other alignments takes the copy itself)
        bool defaults = true;
        gsys::RenderViewCamera cameras[3];
        for (int i = 0; i < 3; i++) {
            pools[i].InitializeMapped(reinterpret_cast<void*>(in[i].base), 0);
            memory[i].SetUp(nullptr, in[i].memory == 2 ? &pools[i] : nullptr, 0);
            blocks[i].alignment = in[i].alignment;
            defaults &= in[i].alignment == 0;
            for (agl::UniformBlock* b : {static_cast<agl::UniformBlock*>(&blocks[i]), &cameras[i].viewBlock}) {
                b->SetLayout(&layouts[in[i].layout]);
                b->SetMemBlock(in[i].memory ? &memory[i] : nullptr);
                b->SetMemoryPoolOffset(in[i].offset);
                b->SetSize(in[i].size);
                b->SetElementCount(static_cast<u16>(in[i].elements));
                b->SetCopies(static_cast<u8>(in[i].copies));
            }
        }
        g_copies.clear();
        g_run = true;
        if (k.kind == 0) {
            gsys::CopyBlockMembers(blocks[0], blocks[1], {k.first, k.last, k.dstFirst, k.srcCopy, k.srcElement, k.dstCopy, k.dstElement});
        } else if (k.kind == 1 && defaults) {
            gsys::UpdateViewPoolClocks(cameras, k.count, k.view);
        } else if (k.view != 0) {
            const bool clamped = k.kind == 1 && k.view >= static_cast<uint32_t>(k.count);
            gsys::CopyViewClocks(blocks[0], blocks[clamped ? 0 : k.view]);
        }
        g_run = false;
        if (g_copies != want && bad++ < 8) {
            std::printf("case %u kind %u:", c, k.kind);
            for (auto& x : g_copies) std::printf(" libs %#lx %#lx %#lx", x.dst, x.src, x.size);
            for (auto& x : want) std::printf(" engine %#lx %#lx %#lx", x.dst, x.src, x.size);
            std::puts("");
        }
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
