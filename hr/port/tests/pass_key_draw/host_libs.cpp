// The libs/ variant of host.cpp: compares gsys::DrawPassByKey (libs/src/gsys/gsys_PassKeyDraw.cpp) with the engine's
// pass_key_draw 0x8028a2a0 from emu.py: the call log and the data region's bytes after. The region is mapped at the
// engine's address and used in place (the pass, the holder, the key, the queue, its records and jobs); the image is
// mapped at its address (the observer's slots may point into it). Stubs as emu.py's: the observer's two methods (the
// engine skips the default enabled slot f_835c3bb0 without calling it; so does the stub, which is that slot's
// behaviour), DrawPassInline, and the command buffer's backend for CallCommands. NVN's call (and the engine's inline
// copy of it) sets the native command buffer's byte +0x10; the backend stub does the same. The holder's command buffer
// backend word (holder +0x18) points at the stub for the run and is restored before the memory compare.
// Build and run: LIBS=1 hr/port/tests/run.sh pass_key_draw [seed]
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "gsys/gsys_PassKeyDraw.h"

namespace {
constexpr uint64_t kImg = 0x80000000, kData = 0x10000000, kDsize = 0x80000;
constexpr uint64_t kObserverNoEvents = 0x835c3bb0;
uint8_t* const g_data = reinterpret_cast<uint8_t*>(kData);

struct Entry {
    uint32_t id;
    std::vector<uint64_t> v;
    uint64_t ret;
    bool operator==(const Entry& o) const { return id == o.id && v == o.v; }
};
const std::vector<Entry>* g_want;
std::vector<Entry> g_got;
uint64_t push(uint32_t id, std::vector<uint64_t> v) {
    const size_t i = g_got.size();
    g_got.push_back({id, std::move(v), 0});
    return i < g_want->size() ? (*g_want)[i].ret : 0;
}
uint64_t q(uint64_t a) { uint64_t v; std::memcpy(&v, reinterpret_cast<const void*>(a), 8); return v; }

class Backend final : public nn::gfx::CommandBufferBackend {
public:
    void CallCommandLists(void* p, s32 n, const u64* hs) override {
        const uint64_t cmd = reinterpret_cast<uint64_t>(p);
        reinterpret_cast<uint8_t*>(p)[0x10] = 1;
        std::vector<uint64_t> v{cmd, static_cast<uint32_t>(n)};
        for (s32 i = 0; i < n; i++) v.push_back(hs[i]);
        push(3, v);
    }
    void BindBlendState(void*, const nn::gfx::BlendTargetState*) override {}
    void BindChannelMaskState(void*, const void*) override {}
    void BindColorState(void*, const void*) override {}
    void SetBlendColor(void*, const f32*) override {}
    void BindDepthStencilState(void*, const void*) override {}
    void SetStencilValueMask(void*, u32, u32) override {}
    void SetStencilMask(void*, u32, u32) override {}
    void SetStencilRef(void*, u32, u32) override {}
    void SetDepthBounds(void*, bool, f32, f32) override {}
    void BindPolygonState(void*, const void*) override {}
    void SetPolygonOffsetClamp(void*, f32, f32, f32) override {}
    void BindMultisampleState(void*, const void*) override {}
    void SetSampleMask(void*, u32) override {}
    void SetDepthClamp(void*, bool) override {}
    void SetRasterizerDiscard(void*, bool) override {}
    void SetConservativeRasterEnable(void*, bool) override {}
    void BindProgram(void*, const void*, u32) override {}
    void BindVertexAttribState(void*, s32, const void*) override {}
    void BindVertexStreamState(void*, s32, const void*) override {}
    void BindVertexBuffer(void*, s32, u64, usize) override {}
    void BindUniformBuffer(void*, u32, s32, u64, usize) override {}
    void BindStorageBuffer(void*, u32, s32, u64, usize) override {}
    u64 GetTextureHandle(void*, u32, u32) override { return 0; }
    void BindTexture(void*, u32, s32, u64) override {}
    void DrawElementsInstanced(void*, u32, u32, u64, s32, s32, s32, s32) override {}
};

template <class T> bool rd(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }
}  // namespace

bool gsys::PassDrawObserver::IsEnabled() {
    const uint64_t fn = q(q(reinterpret_cast<uint64_t>(this)) + 0x10);
    if (fn == kObserverNoEvents) return false;
    return push(1, {fn, reinterpret_cast<uint64_t>(this)}) & 1;
}

void gsys::PassDrawObserver::Notify(const PassDrawEvent& e) {
    uint64_t w[6];
    std::memcpy(w, &e, 0x30);
    push(2, {q(q(reinterpret_cast<uint64_t>(this))), reinterpret_cast<uint64_t>(this), w[0], w[1], w[2], w[3], w[4], w[5]});
}

void gsys::DrawPassInline(RenderQueue* pQueue, agl::JobHolder* pHolder, const PassCallKey* pKey, RmViewRecord* pPass,
                          const u64* pRange, s32 arg5, u32* pOut, PassInlineArg* inlineArg) {
    push(4, {reinterpret_cast<uint64_t>(pQueue), reinterpret_cast<uint64_t>(pHolder), reinterpret_cast<uint64_t>(pKey),
             reinterpret_cast<uint64_t>(pPass), *pRange, static_cast<uint32_t>(arg5), reinterpret_cast<uint64_t>(pOut),
             reinterpret_cast<uint64_t>(inlineArg)});
}

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    const int fd = open(argv[2], O_RDONLY);
    if (fd < 0) return 2;
    const off_t isz = lseek(fd, 0, SEEK_END);
    if (mmap(reinterpret_cast<void*>(kImg), (size_t)isz, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_FIXED_NOREPLACE, fd,
             0) != reinterpret_cast<void*>(kImg)) {
        std::puts("image mmap failed");
        return 2;
    }
    if (mmap(g_data, kDsize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != g_data)
        return 2;
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    uint32_t n = 0, differ = 0, calls = 0;
    if (!rd(f, n)) return 2;
    Backend backend;
    for (uint32_t c = 0; c < n; c++) {
        std::memset(g_data, 0, kDsize);
        uint32_t nc;
        if (!rd(f, nc)) return 2;
        for (uint32_t k = 0; k < nc; k++) {
            uint64_t a;
            uint32_t len;
            if (!rd(f, a) || !rd(f, len)) return 2;
            const bool inData = a >= kData && a + len <= kData + kDsize;
            const bool inImage = a >= kImg && a + len <= kImg + (uint64_t)isz;
            if (!inData && !inImage) { std::printf("chunk %llx outside\n", (unsigned long long)a); return 2; }
            if (std::fread(reinterpret_cast<void*>(a), 1, len, f) != len) return 2;
        }
        uint64_t top, prm[3];
        uint32_t nl;
        if (!rd(f, top) || std::fread(prm, 8, 3, f) != 3 || !rd(f, nl)) return 2;
        std::vector<Entry> want(nl);
        for (Entry& e : want) {
            uint32_t nv;
            if (!rd(f, e.id) || !rd(f, nv)) return 2;
            e.v.resize(nv);
            if (nv && std::fread(e.v.data(), 8, nv, f) != nv) return 2;
            if (!rd(f, e.ret)) return 2;
        }
        std::vector<uint8_t> expect(g_data, g_data + (top - kData));
        uint32_t nr;
        if (!rd(f, nr)) return 2;
        for (uint32_t k = 0; k < nr; k++) {
            uint64_t a;
            uint32_t len;
            if (!rd(f, a) || !rd(f, len) || std::fread(expect.data() + (a - kData), 1, len, f) != len) return 2;
        }
        g_want = &want;
        g_got.clear();
        auto* holder = reinterpret_cast<agl::JobHolder*>(prm[1]);
        uint64_t savedBackend, hostBackend = reinterpret_cast<uint64_t>(&backend);
        std::memcpy(&savedBackend, reinterpret_cast<uint8_t*>(holder) + 0x18, 8);
        std::memcpy(reinterpret_cast<uint8_t*>(holder) + 0x18, &hostBackend, 8);
        gsys::DrawPassByKey(*reinterpret_cast<gsys::RmViewRecord*>(prm[0]), *holder,
                            *reinterpret_cast<const gsys::PassCallKey*>(prm[2]));
        std::memcpy(reinterpret_cast<uint8_t*>(holder) + 0x18, &savedBackend, 8);
        calls += nl;
        const bool log_ok = g_got == want;
        const bool mem_ok = std::memcmp(g_data, expect.data(), expect.size()) == 0;
        if ((!log_ok || !mem_ok) && differ++ < 5) {
            std::printf("case %u:", c);
            if (!mem_ok)
                for (size_t k = 0, shown = 0; k < expect.size() && shown < 12; k++)
                    if (g_data[k] != expect[k]) std::printf(" +%llx %02x/%02x", (unsigned long long)(kData + k), g_data[k], expect[k]), shown++;
            if (!log_ok) {
                size_t k = 0;
                while (k < g_got.size() && k < want.size() && g_got[k] == want[k]) k++;
                std::printf(" log %zu/%zu, first differ at %zu", g_got.size(), want.size(), k);
                if (k < want.size()) std::printf(" (want id %u)", want[k].id);
            }
            std::printf("\n");
        }
    }
    std::printf("calls: %u\npass_key_draw: %u cases, %u differ\n", n, n, differ);
    return differ ? 1 : 0;
}
