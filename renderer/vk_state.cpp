// The NVN state of a list (vk_state.h): the ops as the frozen job walk applies them (gpu/legacy/vk/eng_job.cpp 956-1086), and
// the graphics stages' driver banks and root tables (gpu/legacy/vk/vk_bank.cpp driver_bank_word / driver_bank_fill, graphics stages only: compute's
// packed bank and the task / mesh pointer table are not this stage's).
#include <algorithm>
#include <bit>
#include <cstdio>
#include <cstring>

#include "vk_counters.h"
#include "vk_state.h"

namespace hsd {
namespace {

enum { ST_DEFERRED, ST_DEFERRED_BUFS, ST_CONDS, ST_COUNT };
struct StateStats;
ThreadCounters<StateStats, ST_COUNT> st;

constexpr uint32_t kSsboTable[kStages] = {0x110, 0x510, 0x410, 0x210, 0x310, 0, 0x670, 0x770};

}  // namespace

void state_set_viewports(DState& s, int first, int n, const float (*rects)[4]) {
    s.dyn_gen++;
    if (first == 0 && n > 0 && rects) std::memcpy(s.viewport, rects[0], 16);
}
void state_set_scissor(DState& s, int x, int y, int w, int h) {
    s.dyn_gen++;
    s.scissor[0] = x, s.scissor[1] = y, s.scissor[2] = w, s.scissor[3] = h;
}
void state_set_depth_range(DState& s, float near_z, float far_z) {
    s.dyn_gen++;
    s.depth_near = near_z, s.depth_far = far_z;
}
void state_bind_program(DState& s, const nvn_prog* prog, int stages) {
    if ((stages & NVN_SHADER_STAGE_COMPUTE_BIT) && !(stages & ~NVN_SHADER_STAGE_COMPUTE_BIT)) return;
    const bool had = s.has_prog;
    const uint64_t was = s.prog.serial;
    if (prog) s.prog = *prog;
    s.has_prog = prog != nullptr && prog->nstage > 0;
    if (had != s.has_prog || was != s.prog.serial) s.prog_gen++;
}
void state_bind_blend(DState& s, const nvn_blend_st& st) {
    s.dyn_gen++;
    s.blend[st.target & 7] = st;
}
void state_bind_color(DState& s, const nvn_color_st& st) {
    s.dyn_gen++;
    s.color = st;
}
void state_bind_channel_mask(DState& s, const nvn_chmask_st& st) {
    s.dyn_gen++;
    s.chmask = st;
}
void state_bind_multisample(DState& s, const nvn_ms_st& st) {
    s.dyn_gen++;
    s.ms = st;
}
void state_bind_polygon(DState& s, const nvn_poly_st& st) {
    s.dyn_gen++;
    s.poly = st;
}
void state_bind_depth_stencil(DState& s, const nvn_ds_st& st) {
    s.dyn_gen++;
    s.ds = st;
}
void state_bind_vertex_attribs(DState& s, int first, int n, const uint32_t* st_in) {
    (void)first;
    uint32_t was[16];
    std::memcpy(was, s.vattr, sizeof was);
    const int nwas = s.nvattr;
    std::memset(s.vattr, 0, sizeof s.vattr);
    const int cnt = std::clamp(n, 0, 16);
    if (st_in && cnt > 0) std::memcpy(s.vattr, st_in, (size_t)cnt * sizeof(uint32_t));
    s.nvattr = cnt;
    if (nwas != s.nvattr || std::memcmp(was, s.vattr, sizeof was)) s.vi_gen++;
}
void state_bind_vertex_streams(DState& s, int first, int n, const nvn_vs_st* st_in) {
    if (!st_in) return;
    for (int i = 0; i < n && first + i < 16; i++)
        if (first + i >= 0 && std::memcmp(&s.vstream[first + i], &st_in[i], sizeof st_in[i]))
            s.vstream[first + i] = st_in[i], s.vi_gen++;
}
void state_bind_vertex_buffers(DState& s, int first, int n, const NVNbufferRange* ranges) {
    if (!ranges) return;
    for (int i = 0; i < n && first + i < 16; i++)
        if (first + i >= 0) s.vbuf[first + i] = ranges[i];
}
void state_bind_uniform_buffer(DState& s, int stage, int slot, uint64_t addr, uint64_t size) {
    if (stage < 0 || stage >= kStages || slot < 0 || slot >= 16) return;
    BufBind& u = s.ubo[stage][slot];
    if (u.addr != addr || u.size != size) u.addr = addr, u.size = size, s.ubo_gen++;
}
void state_bind_storage_buffer(DState& s, int stage, int slot, uint64_t addr, uint64_t size) {
    if (stage < 0 || stage >= kStages || slot < 0 || slot >= 16) return;
    BufBind& u = s.ssbo[stage][slot];
    if (u.addr != addr || u.size != size) {
        u.addr = addr, u.size = size;
        if (stage < kBankStages) s.bank_gen[stage]++;
    }
}
void state_bind_buffers_deferred(DState& s, bool ssbo, int stage, int first, int n, uint64_t src, const NVNbufferRange* ranges) {
    if (stage < 0 || stage >= kStages) return;
    bool changed = false;
    if (ranges) {
        for (int i = 0; i < n && i < 16; i++) {
            const int index = first + i;
            if (index < 0 || index >= 16) continue;
            BufBind& u = (ssbo ? s.ssbo : s.ubo)[stage][index];
            changed |= u.addr != ranges[i].address || u.size != ranges[i].size;
            u.addr = ranges[i].address, u.size = ranges[i].size;
        }
    }
    if (src) st.add(ST_DEFERRED_BUFS);
    if (changed && ssbo && stage < kBankStages) s.bank_gen[stage]++;
    if (changed && !ssbo) s.ubo_gen++;
}
void state_bind_handles(DState& s, int kind, int stage, int first, int n_in, uint64_t src, const uint64_t* handles) {
    if (stage < 0 || stage >= kBankStages || first < 0) return;
    uint32_t* to = kind == 0 ? s.tex[stage] : kind == 1 ? s.samp[stage] : s.img[stage];
    const int lim = kind == 2 ? 32 : 128;
    const int n = std::clamp(std::min(n_in, lim - first), 0, 32);
    bool changed = false;
    if (handles)
        for (int k = 0; k < n; k++) changed |= to[first + k] != (uint32_t)handles[k], to[first + k] = (uint32_t)handles[k];
    uint64_t* sp = kind == 0 ? s.tex_src[stage] : kind == 1 ? s.samp_src[stage] : s.img_src[stage];
    for (int k = 0; k < n; k++) {
        const uint64_t was = sp[first + k], now = src ? src + 8ull * k : 0;
        if (!was != !now) s.deferred[stage] += now ? 1 : (uint32_t)-1;
        changed |= was != now;
        sp[first + k] = now;
    }
    if (changed) s.bank_gen[stage]++;
    if (src) st.add(ST_DEFERRED, n);
}
void state_push_constants(DState& s, uint32_t stage, uint32_t offset, uint32_t size, const void* data) {
    if (stage == 5 || stage >= (uint32_t)kBankStages || !data || !size || offset + size > kPushBytes) return;
    std::memcpy(s.push[stage] + offset, data, size);
    s.pushed |= 1u << stage;
    s.bank_gen[stage]++;
}
void state_set_stencil(DState& s, int face, int which, int value) {
    s.dyn_gen++;
    for (int f = 0; f < 2; f++) {
        if (!(face & (1 << f))) continue;
        if (which == 0) s.stencil_value_mask[f] = (uint32_t)value;
        else if (which == 1) s.stencil_mask[f] = (uint32_t)value;
        else s.stencil_ref[f] = (uint32_t)value;
    }
}
void state_set_polygon_offset(DState& s, float factor, float units, float clamp) {
    s.dyn_gen++;
    s.poly_offset[0] = factor, s.poly_offset[1] = units, s.poly_offset[2] = clamp;
}
void state_set_blend_color(DState& s, const float rgba[4]) {
    s.dyn_gen++;
    if (rgba) std::memcpy(s.blend_color, rgba, 16);
}
void state_set_primitive_restart(DState& s, bool enable) {
    s.dyn_gen++;
    s.restart = enable;
}
void state_set_depth_clamp(DState& s, bool enable) {
    s.dyn_gen++;
    s.depth_clamp = enable;
}
void state_set_rasterizer_discard(DState& s, bool enable) {
    s.dyn_gen++;
    s.raster_discard = enable;
}
void state_set_render_enable(DState& s, bool enable) {
    s.render_enabled = enable;
    s.conditional = false;
}
void state_set_render_enable_conditional(DState& s) {
    s.conditional = true;
    st.add(ST_CONDS);
}

uint32_t bank_word(const DState& s, int bank, int stage, uint32_t offset) {
    if (stage < 0 || stage >= kBankStages || offset + 4 > 0xA00 || (offset & 3)) return 0;
    auto lo = [](uint64_t v) { return (uint32_t)v; };
    if (bank == 2) {   // (handles' low words, 8 bytes a slot: textures 0x20 (32) and 0x168 (128), images 0x120 (9), samplers 0x568)
        if (offset & 7) return 0;
        if (offset >= 0x568 && offset < 0x568 + 8 * 128) return lo(s.samp[stage][(offset - 0x568) / 8]);
        if (offset >= 0x168 && offset < 0x168 + 8 * 128) return lo(s.tex[stage][(offset - 0x168) / 8]);
        if (offset >= 0x120 && offset < 0x120 + 8 * 9) return lo(s.img[stage][(offset - 0x120) / 8]);
        if (offset >= 0x20 && offset < 0x20 + 8 * 32) return lo(s.tex[stage][(offset - 0x20) / 8]);
        return 0;
    }
    if (bank != 0) return 0;
    const uint32_t base = kSsboTable[stage];
    if (base && offset >= base && offset < base + 16 * 16) {
        const BufBind& e = s.ssbo[stage][(offset - base) / 16];
        switch ((offset - base) % 16) {
        case 0: return lo(e.addr);
        case 4: return (uint32_t)(e.addr >> 32);
        case 8: return (uint32_t)e.size;
        default: return 0;
        }
    }
    if (stage == 0 && offset == 0x610) return std::bit_cast<uint32_t>(2047.9375f);
    return 0;
}

void bank_fill(const DState& s, int bank, int stage, uint8_t* d, uint32_t n, uint32_t w, uint32_t h) {
    std::memset(d, 0, n);
    if (stage < 0 || stage >= kBankStages) return;
    auto put = [&](uint32_t off, uint32_t v) {
        if (off + 4 <= n) std::memcpy(d + off, &v, 4);
    };
    if (bank == kRootBank) {
        if (s.pushed >> stage & 1) {
            std::memcpy(d, s.push[stage], std::min(n, kPushBytes));
            return;
        }
        // (the blit block of a blit over the whole render area: texel size, size, texel size, UV scale 1, the UV clamp
        // rectangle 0,0..1,1, a zero dither bias, the source rectangle 0,0..w-1,h-1)
        const float fw = (float)std::max(w, 1u), fh = (float)std::max(h, 1u);
        const auto f = [](float v) { return std::bit_cast<uint32_t>(v); };
        put(0x0, f(1.0f / fw)), put(0x4, f(1.0f / fh)), put(0x8, f(fw)), put(0xc, f(fh));
        put(0x10, f(1.0f / fw)), put(0x14, f(1.0f / fh)), put(0x18, f(1.0f)), put(0x1c, f(1.0f));
        put(0x38, f(1.0f)), put(0x3c, f(1.0f));
        put(0x58, (uint32_t)fw - 1), put(0x5c, (uint32_t)fh - 1);
        return;
    }
    if (bank == 2) {
        for (uint32_t i = 0; i < 32 && 0x20 + 8 * i < n; i++) put(0x20 + 8 * i, (uint32_t)s.tex[stage][i]);
        for (uint32_t i = 0; i < 9 && 0x120 + 8 * i < n; i++) put(0x120 + 8 * i, (uint32_t)s.img[stage][i]);
        for (uint32_t i = 0; i < 128 && 0x168 + 8 * i < n; i++) put(0x168 + 8 * i, (uint32_t)s.tex[stage][i]);
        for (uint32_t i = 0; i < 128 && 0x568 + 8 * i < n; i++) put(0x568 + 8 * i, (uint32_t)s.samp[stage][i]);
        return;
    }
    if (bank != 0) return;
    if (const uint32_t base = kSsboTable[stage])
        for (uint32_t i = 0; i < 16 && base + 16 * i < n; i++) {
            const BufBind& e = s.ssbo[stage][i];
            put(base + 16 * i, (uint32_t)e.addr), put(base + 16 * i + 4, (uint32_t)(e.addr >> 32)), put(base + 16 * i + 8, (uint32_t)e.size);
        }
    if (stage == 0) put(0x610, std::bit_cast<uint32_t>(2047.9375f));
}

void state_stats(char* out, size_t cap, double frames) {
    std::snprintf(out, cap, "state: deferred handle binds %.1f a frame, deferred buffer binds %.1f, render conditions %.1f",
                  st.take(ST_DEFERRED) / frames, st.take(ST_DEFERRED_BUFS) / frames, st.take(ST_CONDS) / frames);
}

}  // namespace hsd
