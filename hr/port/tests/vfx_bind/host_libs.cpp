// The libs/ variant of host.cpp: compares nn::gfx::CommandBuffer's binds (libs/src/gfx/gfx_CommandBuffer.cpp),
// nn::vfx::TemporaryBuffer's Map / Flush / constant and storage binds, nn::vfx::EmitterBuffer::BindConstantBuffer,
// gsys::ApplyVfxBlendOverride and nn::gfx's stage converters with the engine's helpers from emu.py (the kinds in emu.py's
// header): the result and the NVN call log bitwise (every NVN call through the host backend, which writes the entry
// the engine's proc stub wrote: the native command buffer [cmd+0xd0] / the device [[cmd+8]], then the arguments in
// the NVN order, 32-bit ones as words, floats as their bits; each call takes the next value of the case's return
// script). The data region is mapped at emu.py's address and used in place: the command buffer is the guest's object
// (its +0x10 word, the host backend's place, points at the host backend for the run), the buffers and states are
// the guest's. nn::gfx::detail::MapBufferHandle / FlushBufferHandle (nvnBufferMap / nvnBufferFlushMappedRange in the
// engine, declared in libs) log as emu.py's stubs.
// gsys::ApplyVfxBlendOverride takes the command buffer and the gsys blend states as arguments where the engine's
// vfx_gsys_blend_override reads them itself (the camera block's gfx context +0xb0, its command buffer at +0x08; the
// gsys object g_84e41668 + 0xef18 / 0xef40 / 0xef68): the host passes those same objects, as hr's caller does.
// Build and run: LIBS=1 hr/port/tests/run.sh vfx_bind [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <vector>

#include "gsys/gsys_VfxCallback.h"
#include "gsys/gsys_VfxDraw.h"
#include "nn/gfx/gfx_Buffer.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/vfx/vfx_EmitterBuffer.h"
#include "nn/vfx/vfx_TemporaryBuffer.h"

namespace {

constexpr uint64_t kData = 0x10000000, kDataSize = 0x40000;
uint8_t* const g_data = reinterpret_cast<uint8_t*>(kData);

template <class T> bool rd(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }
template <class T> T* P(uint64_t a) { return reinterpret_cast<T*>(a); }
uint64_t A(const void* p) { return reinterpret_cast<uint64_t>(p); }
uint64_t Q(const void* p) {
    uint64_t v;
    std::memcpy(&v, p, 8);
    return v;
}
uint64_t F(float f) {
    uint32_t u;
    std::memcpy(&u, &f, 4);
    return u;
}

// emu.py's NVN table order (log id 0x700 + index)
enum Nvn : uint32_t {
    kBindProgram = 0x700, kBindUniformBuffer, kBindStorageBuffer, kBindBlendState, kBindChannelMaskState,
    kBindColorState, kSetBlendColor, kBindDepthStencilState, kSetStencilValueMask, kSetStencilMask, kSetStencilRef,
    kSetDepthBounds, kBindPolygonState, kSetPolygonOffsetClamp, kBindMultisampleState, kSetSampleMask,
    kSetDepthClamp, kSetRasterizerDiscard, kSetConservativeRasterEnable, kGetTextureHandle, kBindTexture,
    kBindVertexAttribState, kBindVertexStreamState, kBindVertexBuffer, kBufferMap, kBufferFlushMappedRange,
};

struct Run {
    std::vector<uint8_t> log;
    std::vector<uint64_t> rets;
    size_t next = 0;
    bool short_script = false;
    uint64_t ret() {
        if (next >= rets.size()) {
            short_script = true;
            return 0;
        }
        return rets[next++];
    }
    void put32(uint32_t v) { log.insert(log.end(), (uint8_t*)&v, (uint8_t*)&v + 4); }
    void put64(uint64_t v) { log.insert(log.end(), (uint8_t*)&v, (uint8_t*)&v + 8); }
    /// One NVN call: its entry, then the next return of the script (the call's result)
    uint64_t call(uint32_t id, std::initializer_list<uint64_t> vals) {
        put32(id);
        put32((uint32_t)vals.size());
        for (uint64_t v : vals) put64(v);
        return ret();
    }
};
Run* g_run;

class Backend final : public nn::gfx::CommandBufferBackend {
public:
    void BindBlendState(void* p, const nn::gfx::BlendTargetState* s) override { g_run->call(kBindBlendState, {A(p), A(s)}); }
    void BindChannelMaskState(void* p, const void* s) override { g_run->call(kBindChannelMaskState, {A(p), A(s)}); }
    void BindColorState(void* p, const void* s) override { g_run->call(kBindColorState, {A(p), A(s)}); }
    void SetBlendColor(void* p, const f32* rgba) override { g_run->call(kSetBlendColor, {A(p), A(rgba)}); }
    void BindDepthStencilState(void* p, const void* s) override { g_run->call(kBindDepthStencilState, {A(p), A(s)}); }
    void SetStencilValueMask(void* p, u32 faces, u32 m) override { g_run->call(kSetStencilValueMask, {A(p), faces, m}); }
    void SetStencilMask(void* p, u32 faces, u32 m) override { g_run->call(kSetStencilMask, {A(p), faces, m}); }
    void SetStencilRef(void* p, u32 faces, u32 r) override { g_run->call(kSetStencilRef, {A(p), faces, r}); }
    void SetDepthBounds(void* p, bool on, f32 n, f32 f) override {
        g_run->call(kSetDepthBounds, {A(p), (uint64_t)on, F(n), F(f)});
    }
    void BindPolygonState(void* p, const void* s) override { g_run->call(kBindPolygonState, {A(p), A(s)}); }
    void SetPolygonOffsetClamp(void* p, f32 factor, f32 units, f32 clamp) override {
        g_run->call(kSetPolygonOffsetClamp, {A(p), F(factor), F(units), F(clamp)});
    }
    void BindMultisampleState(void* p, const void* s) override { g_run->call(kBindMultisampleState, {A(p), A(s)}); }
    void SetSampleMask(void* p, u32 m) override { g_run->call(kSetSampleMask, {A(p), m}); }
    void SetDepthClamp(void* p, bool on) override { g_run->call(kSetDepthClamp, {A(p), (uint64_t)on}); }
    void SetRasterizerDiscard(void* p, bool on) override { g_run->call(kSetRasterizerDiscard, {A(p), (uint64_t)on}); }
    void SetConservativeRasterEnable(void* p, bool on) override {
        g_run->call(kSetConservativeRasterEnable, {A(p), (uint64_t)on});
    }
    void BindProgram(void* p, const void* program, u32 bits) override { g_run->call(kBindProgram, {A(p), A(program), bits}); }
    void BindVertexAttribState(void* p, s32 n, const void* s) override {
        g_run->call(kBindVertexAttribState, {A(p), (uint32_t)n, A(s)});
    }
    void BindVertexStreamState(void* p, s32 n, const void* s) override {
        g_run->call(kBindVertexStreamState, {A(p), (uint32_t)n, A(s)});
    }
    void BindVertexBuffer(void* p, s32 index, u64 address, usize size) override {
        g_run->call(kBindVertexBuffer, {A(p), (uint32_t)index, address, size});
    }
    void BindUniformBuffer(void* p, u32 stage, s32 slot, u64 address, usize size) override {
        g_run->call(kBindUniformBuffer, {A(p), stage, (uint32_t)slot, address, size});
    }
    void BindStorageBuffer(void* p, u32 stage, s32 slot, u64 address, usize size) override {
        g_run->call(kBindStorageBuffer, {A(p), stage, (uint32_t)slot, address, size});
    }
    // the command buffer's device word [cmd+8] holds the NVN device (nvnDeviceGetTextureHandle's first argument)
    u64 GetTextureHandle(void* pDevice, u32 texture, u32 sampler) override {
        return g_run->call(kGetTextureHandle, {Q(pDevice), texture, sampler});
    }
    void BindTexture(void* p, u32 stage, s32 slot, u64 handle) override {
        g_run->call(kBindTexture, {A(p), stage, (uint32_t)slot, handle});
    }
    void DrawElementsInstanced(void*, u32, u32, u64, s32, s32, s32, s32) override { unexpected("DrawElementsInstanced"); }

private:
    [[noreturn]] static void unexpected(const char* what) {
        std::printf("unexpected backend call %s\n", what);
        std::exit(2);
    }
};
Backend g_backend;

/// The guest's command buffer at cmd, its backend word pointing at the host backend
nn::gfx::CommandBuffer* Cmd(uint64_t cmd) {
    const uint64_t backend = A(&g_backend);
    std::memcpy(P<void>(cmd + 0x10), &backend, 8);
    return P<nn::gfx::CommandBuffer>(cmd);
}

}  // namespace

void* nn::gfx::detail::MapBufferHandle(void* pHandle) {
    return reinterpret_cast<void*>(g_run->call(kBufferMap, {A(pHandle)}));
}

void nn::gfx::detail::FlushBufferHandle(void* pHandle, isize offset, usize size) {
    g_run->call(kBufferFlushMappedRange, {A(pHandle), (uint64_t)offset, size});
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(g_data, kDataSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) !=
        g_data) {
        std::perror("mmap");
        return 2;
    }
    FILE* f = std::fopen(argv[1], "rb");
    uint32_t nk, n;
    if (!f || !rd(f, nk) || !rd(f, n) || nk > 16) return 2;
    const char* names[16] = {"flush", "ring_uniform", "ring_storage", "emitter_uniform", "polygon", "program",
                             "storage", "blend", "gsys_override", "texture", "map", "depth", "vertex_buffer",
                             "vertex_state", "stage", "stage_bits"};
    int bad[16] = {}, logged[16] = {};
    for (uint32_t kind = 0; kind < nk; kind++) {
        for (uint32_t i = 0; i < n; i++) {
            uint32_t k, nchunks;
            if (!rd(f, k) || !rd(f, nchunks) || k != kind) return 3;
            std::memset(g_data, 0, kDataSize);
            for (uint32_t c = 0; c < nchunks; c++) {
                uint64_t a;
                uint32_t len;
                if (!rd(f, a) || !rd(f, len) || a < kData || a + len > kData + kDataSize) return 3;
                if (std::fread(reinterpret_cast<void*>(a), 1, len, f) != len) return 3;
            }
            uint64_t p[8];
            uint32_t nret, loglen;
            uint64_t want_res;
            if (std::fread(p, 8, 8, f) != 8 || !rd(f, nret)) return 3;
            Run run;
            g_run = &run;
            run.rets.resize(nret);
            if (nret && std::fread(run.rets.data(), 8, nret, f) != nret) return 3;
            if (!rd(f, want_res) || !rd(f, loglen)) return 3;
            std::vector<uint8_t> want_log(loglen);
            if (loglen && std::fread(want_log.data(), 1, loglen, f) != loglen) return 3;

            uint64_t res = 0;
            const auto* ring = P<const nn::vfx::TemporaryBuffer>(p[0]);
            switch (kind) {
            case 0: ring->Flush(); break;
            case 1:
                ring->BindConstantBuffer(Cmd(p[1]), (s32)p[2], (nn::gfx::ShaderStage)p[3], (s32)p[4]);
                break;
            case 2:
                ring->BindStorageBuffer(Cmd(p[1]), (s32)p[2], (nn::gfx::ShaderStage)p[3], (s32)p[4]);
                break;
            case 3:
                P<const nn::vfx::EmitterBuffer>(p[0])->BindConstantBuffer(Cmd(p[1]), (s32)p[2],
                                                                           (nn::gfx::ShaderStage)p[3], (s32)p[4]);
                break;
            case 4: Cmd(p[0])->SetRasterizerState(P<const nn::gfx::RasterizerState>(p[1])); break;
            case 5: Cmd(p[0])->SetShader(P<const nn::gfx::Shader>(p[1]), (u32)p[2]); break;
            case 6:
                Cmd(p[0])->SetUnorderedAccessBuffer((s32)p[1], (nn::gfx::ShaderStage)p[2],
                                                    *P<const nn::gfx::GpuAddress>(p[3]), p[4]);
                break;
            case 7: Cmd(p[0])->SetBlendState(P<const nn::gfx::BlendState>(p[1])); break;
            case 8: {
                const auto& args = *P<const nn::vfx::CallbackDrawArgs>(p[2]);
                const auto* gfx = static_cast<gsys::VfxGfxContext*>(args.pCamera->pGfxContext);
                const nn::gfx::BlendState* states[5] = {};
                for (int s = 0; s < 5; s++)
                    if (gsys::VfxBlendStateOffsets[s]) states[s] = P<const nn::gfx::BlendState>(p[3] + gsys::VfxBlendStateOffsets[s]);
                gsys::ApplyVfxBlendOverride(P<nn::vfx::Renderer>(p[0]), p[1], args, Cmd(A(&gfx->commandBuffer)), states);
                break;
            }
            case 9:
                Cmd(p[0])->SetTextureAndSampler((s32)p[1], (nn::gfx::ShaderStage)p[2],
                                                nn::gfx::DescriptorSlot(*P<const u64>(p[3])),
                                                nn::gfx::DescriptorSlot(*P<const u64>(p[4])));
                break;
            case 10: res = A(ring->Map((s32)p[1])); break;
            case 11: Cmd(p[0])->SetDepthStencilState(P<const nn::gfx::DepthStencilState>(p[1])); break;
            case 12: Cmd(p[0])->SetVertexBuffer((s32)p[1], *P<const nn::gfx::GpuAddress>(p[2]), 0, p[3]); break;
            case 13: Cmd(p[0])->SetVertexState(P<const nn::gfx::VertexState>(p[1])); break;
            case 14: res = nn::gfx::ToNvnShaderStage((nn::gfx::ShaderStage)p[0]); break;
            case 15: res = nn::gfx::ToNvnShaderStageBits((u32)p[0]); break;
            }

            const bool ok = res == want_res && !run.short_script && run.next == run.rets.size() && run.log == want_log;
            if (!ok && bad[kind] < 4) {
                std::printf("case %s %u: result engine %llx libs %llx, log %zu / %u bytes%s, returns %zu / %u\n",
                            names[kind], i, (unsigned long long)want_res, (unsigned long long)res, run.log.size(),
                            loglen, run.log == want_log ? " (same)" : " (differs)", run.next, nret);
                size_t d = 0;
                while (d < want_log.size() && d < run.log.size() && want_log[d] == run.log[d]) ++d;
                if (run.log != want_log) {
                    std::printf("case   first log difference at byte %zu (engine/libs):", d);
                    for (size_t e = d & ~(size_t)3; e < d + 16 && e < want_log.size() && e < run.log.size(); ++e)
                        std::printf(" %02x/%02x", want_log[e], run.log[e]);
                    std::printf("\n");
                }
            }
            bad[kind] += !ok;
            logged[kind] += loglen != 0;
        }
    }
    int total = 0;
    for (uint32_t kind = 0; kind < nk; kind++) {
        std::printf("%-16s %u cases, %d differ (cases with NVN calls %d)\n", names[kind], n, bad[kind], logged[kind]);
        total += bad[kind];
    }
    return total ? 1 : 0;
}
