// debug.dlist (vk_dlist.h, docs/dlist.md): the capture's records, its frames' submissions, and the file of each frame.
#include "vk_dlist.h"
#include "vk_dlview.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>

#include "os.h"
#if defined(__linux__)
#include <execinfo.h>
#include <link.h>
#endif
#include "vk_internal.h"
#include "vk_lists.h"
#include "vk_packet.h"
#include "vk_pool.h"
#include "vk_shader.h"

namespace hsd {

constexpr int kHostFrames = 16;

struct DlCap {
    std::vector<uint8_t> buf;
    // (the issuer of its last record, as the host gave it, and its number)
    int libs = -1, nframes = 0;
    const char* labels[4]{};
    uint64_t frames[3]{};
    uint64_t host[kHostFrames]{};   // (the host's return addresses, from the executable's start: libs' functions)
    uint32_t issuer = UINT32_MAX;
    // (what the renderer did not run: the offset of the command's record being run now (dlist_put, dlist_call, a packet's
    // record by dlist_replay_at), each packet record's offset, and the records not run with why)
    uint32_t cur = UINT32_MAX;
    std::vector<uint32_t> pkt_at;
    std::vector<std::pair<uint32_t, const char*>> skips;
};

namespace {

// (@k: k presents after the shots' anchor, the present the anchor is seen at once known (dlist_present); from is -1
// until then)
struct Window {
    std::atomic<int64_t> from{-1};
    int64_t frames = 1, after_anchor = -1;
};
Window& window() {
    static Window w;
    static const bool read = [] {
        const char* v = dbg_value(SET_DBG_DLIST);
        if (!v || !*v) return true;
        char* end = nullptr;
        if (*v == '@') w.after_anchor = std::strtoll(v + 1, &end, 0);
        else w.from.store(std::strtoll(v, &end, 0), std::memory_order_relaxed);
        if (end && *end == '+') w.frames = std::max<int64_t>(1, std::strtoll(end + 1, nullptr, 0));
        return true;
    }();
    (void)read;
    return w;
}std::atomic<int64_t> view_from{-1};   // (the viewer's frame, dlist_capture; -1 none)
// (lists begun from two presents before the first frame on: a frame's lists are recorded while the one before is presented)
bool recording(uint64_t n) {
    const Window& w = window();
    const int64_t v = view_from.load(std::memory_order_relaxed), from = w.from.load(std::memory_order_relaxed);
    return (from >= 0 && (int64_t)n + 2 >= from && (int64_t)n < from + w.frames) || (v >= 0 && (int64_t)n + 2 >= v && (int64_t)n <= v);
}
bool submitting(uint64_t n) {
    const Window& w = window();
    const int64_t v = view_from.load(std::memory_order_relaxed), from = w.from.load(std::memory_order_relaxed);
    return (from >= 0 && (int64_t)n >= from && (int64_t)n < from + w.frames) || (v >= 0 && (int64_t)n == v);
}
std::atomic<bool> armed{false};
void arm(bool on) {
    if (armed.exchange(on) != on) hos_issuer_armed = on ? 1 : 0;
}

// ---- issuers: one table for the run, numbered as first seen
struct Issuer {
    int libs = 0;
    std::vector<std::string> labels;   // (innermost first)
    uint64_t frames[3]{};
    int nframes = 0;
    uint64_t host[kHostFrames]{};
};
std::mutex issuer_mu;
std::unordered_map<std::string, uint32_t> issuer_ids;
std::vector<Issuer> issuers;

uint32_t issuer_id(const DlCap& c) {
    std::string key(reinterpret_cast<const char*>(&c.libs), sizeof c.libs);
    key.append(reinterpret_cast<const char*>(c.labels), sizeof c.labels);
    key.append(reinterpret_cast<const char*>(c.frames), sizeof c.frames);
    key.append(reinterpret_cast<const char*>(c.host), sizeof c.host);
    std::lock_guard lk(issuer_mu);
    auto [it, made] = issuer_ids.try_emplace(std::move(key), (uint32_t)issuers.size());
    if (made) {
        Issuer i;
        i.libs = c.libs, i.nframes = c.nframes;
        for (const char* l : c.labels)
            if (l) i.labels.emplace_back(l);
        std::memcpy(i.frames, c.frames, sizeof i.frames);
        std::memcpy(i.host, c.host, sizeof i.host);
        issuers.push_back(std::move(i));
    }
    return it->second;
}

void append(DlCap& c, uint32_t kind, const void* rec, size_t n, const void* extra = nullptr, size_t extra_n = 0) {
    const size_t at = c.buf.size(), total = n + extra_n, padded = (total + 7) & ~(size_t)7;
    c.buf.resize(at + sizeof(PktHdr) + padded);
    const PktHdr h{kind, (uint32_t)total};
    std::memcpy(c.buf.data() + at, &h, sizeof h);
    if (n) std::memcpy(c.buf.data() + at + sizeof h, rec, n);
    if (extra_n && extra) std::memcpy(c.buf.data() + at + sizeof h + n, extra, extra_n);
}

/// The issuer of the command being recorded on this thread: a record when it is another than the list's last one
/// The host's return addresses on this thread now, from the executable's start (ounce dlist names them from its symbols:
/// the libs function that recorded the command, past the NVN procs and the renderer)
void host_frames(uint64_t (&out)[kHostFrames]) {
#if defined(__linux__)
    static const uintptr_t base = [] {
        uintptr_t b = 0;
        dl_iterate_phdr([](dl_phdr_info* i, size_t, void* p) { *static_cast<uintptr_t*>(p) = i->dlpi_addr; return 1; }, &b);
        return b;
    }();
    void* f[kHostFrames + 2];
    const int n = backtrace(f, kHostFrames + 2);
    for (int k = 2; k < n; k++) out[k - 2] = (uint64_t)((uintptr_t)f[k] - base);   // (past this and note_issuer)
#else
    (void)out;
#endif
}

void note_issuer(DlCap& c) {
    int libs = 0, nframes = 3;
    const char* labels[4]{};
    uint64_t frames[3]{};
    hos_issuer_get(&libs, labels, 4, frames, &nframes);
    uint64_t host[kHostFrames]{};
    host_frames(host);
    // (a libs call's frames are where the game last entered the host: kept, they name the game's caller)
    if (libs == c.libs && nframes == c.nframes && !std::memcmp(labels, c.labels, sizeof labels) && !std::memcmp(frames, c.frames, sizeof frames) &&
        !std::memcmp(host, c.host, sizeof host))
        return;
    std::memcpy(c.host, host, sizeof host);
    c.libs = libs, c.nframes = nframes;
    std::memcpy(c.labels, labels, sizeof labels);
    std::memcpy(c.frames, frames, sizeof frames);
    const uint32_t id = issuer_id(c);
    if (id == c.issuer) return;
    c.issuer = id;
    append(c, DL_ISSUER, &id, sizeof id);
}

void tex(DlCap& c, uint32_t slot, const nvn_tex* t) {
    if (!t) return;
    DlTex r{};
    r.slot = slot, r.t = *t;
    append(c, DL_TEX, &r, sizeof r);
}
/// The texture objects a command names, as records before it (the objects are the game's, changed later)
void note_textures(DlCap& c, uint32_t kind, const uint8_t* p) {
    switch (kind) {
    case CMD_SET_RENDER_TARGETS: {
        const auto r = pkt_get<PSetRT>(p);
        for (int i = 0; i < r.n && i < 8; i++) tex(c, (uint32_t)i, r.color[i]);
        tex(c, 8, r.depth);
        break;
    }
    case CMD_COPY_BUFFER_TO_TEXTURE:
    case CMD_COPY_TEXTURE_TO_BUFFER: tex(c, 0, pkt_get<PCopyBT>(p).tex); break;
    case CMD_COPY_TEXTURE_TO_TEXTURE: {
        const auto r = pkt_get<PCopyTT>(p);
        tex(c, 0, r.src), tex(c, 1, r.dst);
        break;
    }
    case CMD_CLEAR_TEXTURE: tex(c, 0, pkt_get<PClearTex>(p).tex); break;
    default: break;
    }
}

// ---- the frames: each one's submissions in order, their lists held until written (DlFrame)
using Frame = DlFrame;

uint32_t fnv_bytes(const uint8_t* p, size_t n) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 16777619u;
    return h;
}
/// A uniform block's bytes as they are now (the game wrote them before submitting): their hash, 0 when unreadable
uint32_t ubo_hash(uint64_t addr, uint64_t size) {
    static thread_local std::vector<uint8_t> b;
    const size_t n = (size_t)std::min<uint64_t>(size, 64 * 1024);
    if (!addr || !n) return 0;
    b.resize(n);
    return nvn_gpu_read(addr, b.data(), n) ? fnv_bytes(b.data(), n) : 0;
}
/// The hashes of the uniform blocks a captured list binds, its calls' first, in the order the writer reads them
void ubo_hashes(const List* l, std::vector<uint32_t>& out, int depth) {
    if (!l->dl) return;
    const std::vector<uint8_t>& buf = l->dl->buf;
    for (size_t at = 0; at + sizeof(PktHdr) <= buf.size();) {
        PktHdr h;
        std::memcpy(&h, buf.data() + at, sizeof h);
        const uint8_t* p = buf.data() + at + sizeof h;
        const size_t step = sizeof h + ((h.size + 7) & ~(size_t)7);
        if (at + step > buf.size()) break;
        at += step;
        if (h.kind == DL_CALL) {
            if (depth < 8) ubo_hashes(pkt_get<const List*>(p), out, depth + 1);
        } else if (h.kind == CMD_BIND_UNIFORM_BUFFER) {
            const auto r = pkt_get<PBindBuf>(p);
            out.push_back(ubo_hash(r.addr, r.size));
        } else if (h.kind == CMD_BIND_BUFFERS_DEFERRED) {
            const auto r = pkt_get<PBindBufsDef>(p);
            for (int k = 0; k < std::clamp(r.n, 0, 16); k++) {
                NVNbufferRange rg;
                std::memcpy(&rg, p + sizeof r + sizeof rg * k, sizeof rg);
                out.push_back(r.ssbo ? 0 : ubo_hash(rg.address, rg.size));
            }
        }
    }
}
std::mutex frame_mu;
std::vector<Frame> frames_open;

const char* const kKinds[] = {"packet", "load", "job", "layer", "gate", "compute", "head", "immediate"};

const char* prim_name(int p) {
    static const char* const n[] = {"points", "lines", "lineloop", "linestrip", "tris", "tristrip", "trifan", "quads", "quadstrip",
                                    "polygon", "linesadj", "linestripadj", "trisadj", "tristripadj", "patches"};
    return p >= 0 && p < (int)(sizeof n / sizeof *n) ? n[p] : "prim?";
}

/// One frame's file (docs/dlist.md has the format)
struct Writer {
    FILE* o = nullptr;
    const std::vector<uint32_t>* hashes = nullptr;   // (this submission's uniform blocks', in record order)
    size_t hash_at = 0;
    uint32_t next_hash() { return hashes && hash_at < hashes->size() ? (*hashes)[hash_at++] : 0; }
    uint64_t draws = 0, dispatches = 0, lists = 0, uncaptured = 0, not_run = 0;
    std::vector<uint32_t> issuers_used;
    std::unordered_map<uint64_t, nvn_tex> objects;   // (by serial)
    std::vector<uint32_t> ids;                        // (texture ids bound by handle)
    std::vector<uint64_t> programs;                   // (serials)
    uint64_t slot_serial[9]{};

    std::string obj(uint32_t slot) const {
        return slot_serial[slot] ? "x" + std::to_string(slot_serial[slot]) : std::string("-");
    }
    void handles(const char* what, int stage, int first, int n, uint64_t src, const uint64_t* h, bool samplers) {
        std::fprintf(o, "%s %d %d", what, stage, first);
        for (int k = 0; k < n; k++) {
            uint64_t v = h ? h[k] : 0;
            const bool deferred = src != 0;
            if (deferred) {   // (read as the game's array holds it now: written after the frame's submission)
                const void* at = reinterpret_cast<const void*>(static_cast<uintptr_t>(src + 8ull * k));
                v = 0;
                if (hos_mapped_range(at, 8)) std::memcpy(&v, at, 8);
            }
            const uint32_t id = (uint32_t)v & 0xFFFFF, sid = (uint32_t)(v >> 20) & 0xFFF;
            if (!samplers && v) ids.push_back(id);
            if (!v) std::fprintf(o, " %s0", deferred ? "~" : "");
            else if (samplers) std::fprintf(o, " %s%u", deferred ? "~" : "", (uint32_t)v & 0xFFF);
            else std::fprintf(o, " %s%u/%u", deferred ? "~" : "", id, sid);
        }
        std::fputc('\n', o);
    }
    void ranges(const char* what, int first, int n, const NVNbufferRange* r, bool hashed = false) {
        std::fprintf(o, "%s %d", what, first);
        for (int k = 0; k < n; k++) {
            std::fprintf(o, " %llx+%llu", (unsigned long long)r[k].address, (unsigned long long)r[k].size);
            if (hashed) std::fprintf(o, "#%08x", next_hash());
        }
        std::fputc('\n', o);
    }
    static uint32_t fnv(const uint8_t* p, size_t n) {
        uint32_t h = 2166136261u;
        for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 16777619u;
        return h;
    }

    void record(uint32_t kind, const uint8_t* p, uint32_t size) {
        switch (kind) {
        case CMD_SIGNAL_EVENT: { const auto r = pkt_get<PEvent>(p); std::fprintf(o, "sig %llx %u %u\n", (unsigned long long)r.gpu, r.mode, r.value); break; }
        case CMD_WAIT_EVENT: { const auto r = pkt_get<PEvent>(p); std::fprintf(o, "wait %llx %u %u\n", (unsigned long long)r.gpu, r.mode, r.value); break; }
        case CMD_BARRIER: std::fprintf(o, "bar %#x\n", pkt_get<uint32_t>(p)); break;
        case CMD_REPORT_COUNTER: { const auto r = pkt_get<PCounter>(p); std::fprintf(o, "rep %llu %llx\n", (unsigned long long)r.type, (unsigned long long)r.addr); break; }
        case CMD_RESET_COUNTER: std::fprintf(o, "rst %llu\n", (unsigned long long)pkt_get<uint64_t>(p)); break;
        case CMD_SET_RENDER_ENABLE: std::fprintf(o, "ren %d\n", pkt_get<int>(p)); break;
        case CMD_SET_RENDER_ENABLE_CONDITIONAL: { const auto r = pkt_get<PCond>(p); std::fprintf(o, "cond %d %llx\n", r.mode, (unsigned long long)r.addr); break; }
        case CMD_COPY_BUFFER_TO_BUFFER: { const auto r = pkt_get<PCopyBB>(p); std::fprintf(o, "cpbb %llx %llx %llu\n", (unsigned long long)r.src, (unsigned long long)r.dst, (unsigned long long)r.size); break; }
        case CMD_CLEAR_BUFFER: { const auto r = pkt_get<PClearBuf>(p); std::fprintf(o, "clrb %llx %llu %#x\n", (unsigned long long)r.dst, (unsigned long long)r.size, r.value); break; }
        case CMD_UPDATE_UNIFORM_BUFFER: {
            const auto r = pkt_get<PUpdateUb>(p);
            const size_t n = std::min<size_t>(r.size, size >= sizeof r ? size - sizeof r : 0);
            std::fprintf(o, "uub %llx %llu #%08x\n", (unsigned long long)r.dst, (unsigned long long)r.size, fnv(p + sizeof r, n));
            break;
        }
        case CMD_SET_COPY_ROW_STRIDE: std::fprintf(o, "stride %lld\n", (long long)pkt_get<int64_t>(p)); break;
        case CMD_COPY_BUFFER_TO_TEXTURE: { const auto r = pkt_get<PCopyBT>(p); std::fprintf(o, "cpbt %llx %s %d,%d,%d %dx%dx%d\n", (unsigned long long)r.buf, obj(0).c_str(), r.region.xoffset, r.region.yoffset, r.region.zoffset, r.region.width, r.region.height, r.region.depth); break; }
        case CMD_COPY_TEXTURE_TO_BUFFER: { const auto r = pkt_get<PCopyBT>(p); std::fprintf(o, "cptb %s %llx %d,%d,%d %dx%dx%d\n", obj(0).c_str(), (unsigned long long)r.buf, r.region.xoffset, r.region.yoffset, r.region.zoffset, r.region.width, r.region.height, r.region.depth); break; }
        case CMD_COPY_TEXTURE_TO_TEXTURE: { const auto r = pkt_get<PCopyTT>(p); std::fprintf(o, "cptt %s %s %dx%d %dx%d\n", obj(0).c_str(), obj(1).c_str(), r.sr.width, r.sr.height, r.dr.width, r.dr.height); break; }
        case CMD_CLEAR_COLOR: { const auto r = pkt_get<PClearColor>(p); std::fprintf(o, "clr %d %g,%g,%g,%g m%#x\n", r.index, r.rgba[0], r.rgba[1], r.rgba[2], r.rgba[3], r.mask); break; }
        case CMD_CLEAR_DEPTH_STENCIL: { const auto r = pkt_get<PClearDS>(p); std::fprintf(o, "clrds %g m%d %d m%#x\n", r.depth, r.depth_mask, r.stencil, r.stencil_mask); break; }
        case CMD_CLEAR_TEXTURE: { const auto r = pkt_get<PClearTex>(p); std::fprintf(o, "clrt %s %d,%d %dx%d m%#x\n", obj(0).c_str(), r.region.xoffset, r.region.yoffset, r.region.width, r.region.height, r.mask); break; }
        case CMD_SET_RENDER_TARGETS: {
            const auto r = pkt_get<PSetRT>(p);
            std::fprintf(o, "rt %d", r.n);
            for (int i = 0; i < r.n && i < 8; i++) {
                std::fprintf(o, " c%d=%s", i, r.color[i] ? obj((uint32_t)i).c_str() : "-");
                if (r.color[i] && r.has_cview[i] && (r.cview[i].set_levels || r.cview[i].set_layers))
                    std::fprintf(o, ":%u.%u", r.cview[i].base_level, r.cview[i].min_layer);
            }
            std::fprintf(o, " d=%s", r.depth ? obj(8).c_str() : "-");
            if (r.depth && r.has_dview && (r.dview.set_levels || r.dview.set_layers)) std::fprintf(o, ":%u.%u", r.dview.base_level, r.dview.min_layer);
            std::fputc('\n', o);
            break;
        }
        case CMD_SET_VIEWPORTS: {
            const auto r = pkt_get<PViewports>(p);
            std::fprintf(o, "vp %d", r.first);
            for (int k = 0; k < std::clamp(r.n, 0, 16); k++) {
                float v[4];
                std::memcpy(v, p + sizeof r + 16 * k, 16);
                std::fprintf(o, " %g,%g,%g,%g", v[0], v[1], v[2], v[3]);
            }
            std::fputc('\n', o);
            break;
        }
        case CMD_SET_SCISSOR: { const auto r = pkt_get<PScissor>(p); std::fprintf(o, "sc %d,%d,%d,%d\n", r.x, r.y, r.w, r.h); break; }
        case CMD_SET_DEPTH_RANGE: { const auto r = pkt_get<PDepthRange>(p); std::fprintf(o, "dr %g,%g\n", r.near_z, r.far_z); break; }
        case CMD_BIND_PROGRAM: {
            const auto r = pkt_get<PBindProg>(p);
            if (r.has_prog) programs.push_back(r.prog.serial);
            std::fprintf(o, "prog %llu %#x\n", (unsigned long long)(r.has_prog ? r.prog.serial : 0), r.stages);
            break;
        }
        case CMD_BIND_BLEND_STATE: { const auto r = pkt_get<nvn_blend_st>(p); std::fprintf(o, "blend %u %u,%u,%u,%u %u,%u\n", (unsigned)r.target, (unsigned)r.src_rgb, (unsigned)r.dst_rgb, (unsigned)r.src_a, (unsigned)r.dst_a, (unsigned)r.eq_rgb, (unsigned)r.eq_a); break; }
        case CMD_BIND_COLOR_STATE: { const auto r = pkt_get<nvn_color_st>(p); std::fprintf(o, "cstate %#x %u %u\n", (unsigned)r.blend_en, (unsigned)r.logic_op, (unsigned)r.alpha_func); break; }
        case CMD_BIND_CHANNEL_MASK_STATE: std::fprintf(o, "chmask %#x\n", pkt_get<nvn_chmask_st>(p).mask); break;
        case CMD_BIND_MULTISAMPLE_STATE: { const auto r = pkt_get<nvn_ms_st>(p); std::fprintf(o, "ms %u %u %u\n", r.enable, r.samples, r.a2c); break; }
        case CMD_BIND_POLYGON_STATE: { const auto r = pkt_get<nvn_poly_st>(p); std::fprintf(o, "poly cull%u front%u mode%u ofs%u\n", (unsigned)r.cull, (unsigned)r.front, (unsigned)r.mode, (unsigned)r.offset_en); break; }
        case CMD_BIND_DEPTH_STENCIL_STATE: {
            const auto r = pkt_get<nvn_ds_st>(p);
            std::fprintf(o, "ds t%u w%u f%u s%u %u,%u %u,%u,%u %u,%u,%u\n", (unsigned)r.dt, (unsigned)r.dw, (unsigned)r.df, (unsigned)r.st, (unsigned)r.sf_f,
                         (unsigned)r.sf_b, (unsigned)r.fail_f, (unsigned)r.zfail_f, (unsigned)r.zpass_f, (unsigned)r.fail_b, (unsigned)r.zfail_b, (unsigned)r.zpass_b);
            break;
        }
        case CMD_SET_BLEND_COLOR: { const auto r = pkt_get<PBlendColor>(p); std::fprintf(o, "bc %g,%g,%g,%g\n", r.rgba[0], r.rgba[1], r.rgba[2], r.rgba[3]); break; }
        case CMD_SET_STENCIL: { const auto r = pkt_get<PStencil>(p); std::fprintf(o, "stencil %d %d %d\n", r.face, r.which, r.value); break; }
        case CMD_SET_POLYGON_OFFSET_CLAMP: { const auto r = pkt_get<PPolyOffset>(p); std::fprintf(o, "pofs %g %g %g\n", r.factor, r.units, r.clamp); break; }
        case CMD_SET_DEPTH_CLAMP: std::fprintf(o, "dclamp %d\n", pkt_get<int>(p)); break;
        case CMD_SET_RASTERIZER_DISCARD: std::fprintf(o, "rdisc %d\n", pkt_get<int>(p)); break;
        case CMD_SET_PRIMITIVE_RESTART: { const auto r = pkt_get<PRestart>(p); std::fprintf(o, "prestart %d %d\n", r.enable, r.index); break; }
        case CMD_BIND_VERTEX_ATTRIBS: {
            const auto r = pkt_get<PSlice>(p);
            std::fprintf(o, "va %d", r.first);
            for (int k = 0; k < std::clamp(r.n, 0, 16); k++) {
                nvn_va_st v;
                std::memcpy(&v, p + sizeof r + 4 * k, 4);
                std::fprintf(o, " %u:%u:%u", (unsigned)v.fmt, (unsigned)v.offset, (unsigned)v.stream);
            }
            std::fputc('\n', o);
            break;
        }
        case CMD_BIND_VERTEX_STREAMS: {
            const auto r = pkt_get<PSlice>(p);
            std::fprintf(o, "vs %d", r.first);
            for (int k = 0; k < std::clamp(r.n, 0, 16); k++) {
                nvn_vs_st v;
                std::memcpy(&v, p + sizeof r + sizeof v * k, sizeof v);
                std::fprintf(o, " %u/%u", v.stride, v.divisor);
            }
            std::fputc('\n', o);
            break;
        }
        case CMD_BIND_VERTEX_BUFFERS: {
            const auto r = pkt_get<PSlice>(p);
            NVNbufferRange rg[16];
            const int n = std::clamp(r.n, 0, 16);
            std::memcpy(rg, p + sizeof r, sizeof(NVNbufferRange) * n);
            ranges("vb", r.first, n, rg);
            break;
        }
        case CMD_BIND_UNIFORM_BUFFER: { const auto r = pkt_get<PBindBuf>(p); std::fprintf(o, "ubo %d %d %llx+%llu#%08x\n", r.stage, r.slot, (unsigned long long)r.addr, (unsigned long long)r.size, next_hash()); break; }
        case CMD_BIND_STORAGE_BUFFER: { const auto r = pkt_get<PBindBuf>(p); std::fprintf(o, "ssbo %d %d %llx+%llu\n", r.stage, r.slot, (unsigned long long)r.addr, (unsigned long long)r.size); break; }
        case CMD_BIND_BUFFERS_DEFERRED: {
            const auto r = pkt_get<PBindBufsDef>(p);
            NVNbufferRange rg[16];
            const int n = std::clamp(r.n, 0, 16);
            std::memcpy(rg, p + sizeof r, sizeof(NVNbufferRange) * n);
            char what[32];
            std::snprintf(what, sizeof what, "%s %d", r.ssbo ? "dssbo" : "dubo", r.stage);
            if (r.ssbo) {
                ranges(what, r.first, n, rg);
                for (int k = 0; k < std::clamp(r.n, 0, 16); k++) next_hash();
            } else {
                ranges(what, r.first, n, rg, true);
                for (int k = n; k < std::clamp(r.n, 0, 16); k++) next_hash();
            }
            break;
        }
        case CMD_BIND_TEXTURES:
        case CMD_BIND_SAMPLERS:
        case CMD_BIND_IMAGES: {
            const auto r = pkt_get<PBindHandles>(p);
            uint64_t hs[32];
            const int n = std::clamp(r.n, 0, 32);
            std::memcpy(hs, p + sizeof r, 8 * n);
            handles(kind == CMD_BIND_TEXTURES ? "tex" : kind == CMD_BIND_SAMPLERS ? "smp" : "img", r.stage, r.first, n, r.src, hs, kind == CMD_BIND_SAMPLERS);
            break;
        }
        case CMD_PUSH_CONSTANTS: {
            const auto r = pkt_get<PPushConst>(p);
            const size_t n = std::min<size_t>(r.size, size >= sizeof r ? size - sizeof r : 0);
            std::fprintf(o, "pc %u %u %u #%08x\n", r.stage, r.offset, r.size, fnv(p + sizeof r, n));
            break;
        }
        case CMD_DRAW_ARRAYS: {
            const auto r = pkt_get<PDrawArrays>(p);
            draws++;
            std::fprintf(o, "draw %s %d %d i%d b%d\n", prim_name(r.prim), r.first, r.count, r.instances, r.base_instance);
            break;
        }
        case CMD_DRAW_ELEMENTS: {
            const auto r = pkt_get<PDrawElements>(p);
            draws++;
            std::fprintf(o, "drawx %s u%d %d i%d v%d b%d ib=%llx\n", prim_name(r.prim), r.itype, r.count, r.instances, r.base_vertex, r.base_instance, (unsigned long long)r.ibuf);
            break;
        }
        case CMD_DRAW_INDIRECT: {
            const auto r = pkt_get<PDrawIndirect>(p);
            draws++;
            std::fprintf(o, "drawind %s %s u%d ib=%llx args=%llx count=%llx max%d stride%d\n", r.indexed ? "x" : "a", prim_name(r.prim), r.itype, (unsigned long long)r.ibuf,
                         (unsigned long long)r.indirect, (unsigned long long)r.count_addr, r.max_draws, r.stride);
            break;
        }
        case CMD_DRAW_MESH: {
            const auto r = pkt_get<PDrawMesh>(p);
            draws++;
            std::fprintf(o, "mesh %d %d,%d,%d args=%llx count=%llx max%d stride%d\n", r.kind, r.x, r.y, r.z, (unsigned long long)r.indirect, (unsigned long long)r.count_addr, r.max_draws, r.stride);
            break;
        }
        case CMD_DISPATCH_COMPUTE: { const auto r = pkt_get<PDispatch>(p); dispatches++; std::fprintf(o, "disp %d,%d,%d\n", r.x, r.y, r.z); break; }
        case CMD_DISPATCH_COMPUTE_INDIRECT: dispatches++, std::fprintf(o, "dispind %llx\n", (unsigned long long)pkt_get<uint64_t>(p)); break;
        default: std::fprintf(o, "op%u\n", kind); break;
        }
    }

    /// A list's records; after each that the renderer did not run, a line `! <why>` (after a call's `l` line)
    void records(const DlCap& cap, int depth) {
        const uint8_t* data = cap.buf.data();
        const size_t size = cap.buf.size();
        std::vector<std::pair<uint32_t, const char*>> marks(cap.skips);
        std::stable_sort(marks.begin(), marks.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        size_t mi = 0;
        const auto why_at = [&](size_t rec) -> const char* {
            while (mi < marks.size() && marks[mi].first < rec) mi++;
            return mi < marks.size() && marks[mi].first == rec ? marks[mi].second : nullptr;
        };
        for (size_t at = 0; at + sizeof(PktHdr) <= size;) {
            PktHdr h;
            std::memcpy(&h, data + at, sizeof h);
            const uint8_t* p = data + at + sizeof h;
            const size_t step = sizeof h + ((h.size + 7) & ~(size_t)7);
            if (at + step > size) break;
            const size_t rec = at;
            at += step;
            switch (h.kind) {
            case DL_ISSUER: {
                const uint32_t id = pkt_get<uint32_t>(p);
                issuers_used.push_back(id);
                std::fprintf(o, "@ %u\n", id);
                break;
            }
            case DL_PACKET: {
                const auto r = pkt_get<DlPacket>(p);
                std::fprintf(o, "k %u %s/%u lr=%llx\n", r.serial, kKinds[std::min<uint32_t>(r.kind, 7)], r.load_kind, (unsigned long long)r.lr);
                if (const char* why = why_at(rec)) std::fprintf(o, "! %s\n", why);
                break;
            }
            case DL_END: std::fputs("e\n", o); break;
            case DL_CALL: {
                const List* c = pkt_get<const List*>(p);
                if (depth < 8) list(c, depth + 1, why_at(rec));
                break;
            }
            case DL_TEX: {
                const auto r = pkt_get<DlTex>(p);
                if (r.slot < 9) slot_serial[r.slot] = r.t.serial;
                objects.try_emplace(r.t.serial, r.t);
                break;
            }
            default:
                record(h.kind, p, h.size);
                if (const char* why = why_at(rec)) not_run++, std::fprintf(o, "! %s\n", why);
                break;
            }
            if (h.kind < DL_ISSUER) std::memset(slot_serial, 0, sizeof slot_serial);
        }
    }
    void list(const List* l, int depth, const char* why = nullptr) {
        lists++;
        std::fprintf(o, "l %u %s", l->serial, kKinds[std::min<uint32_t>(l->info.kind, 7)]);
        if (l->info.kind == GPU_LIST_LOAD) std::fprintf(o, "/%u", l->info.load_kind);
        std::fprintf(o, " lr=%llx", (unsigned long long)l->info.lr);
        if (l->info.kind == GPU_LIST_JOB) std::fprintf(o, " key=%llx", (unsigned long long)l->info.pass_key);
        std::fputc('\n', o);
        if (why) not_run++, std::fprintf(o, "! %s\n", why);
        if (l->dl) records(*l->dl, depth);
        else uncaptured++, std::fputs("- not captured\n", o);
        std::fputs("e\n", o);
    }
    void tables() {
        std::sort(issuers_used.begin(), issuers_used.end());
        issuers_used.erase(std::unique(issuers_used.begin(), issuers_used.end()), issuers_used.end());
        {
            std::lock_guard lk(issuer_mu);
            for (uint32_t id : issuers_used) {
                if (id >= issuers.size()) continue;
                const Issuer& i = issuers[id];
                std::fprintf(o, "i %u %s ", id, i.libs ? "libs" : "game");
                if (i.labels.empty()) std::fputc('-', o);
                for (size_t k = 0; k < i.labels.size(); k++) std::fprintf(o, "%s%s", k ? "," : "", i.labels[k].c_str());
                std::fputc(' ', o);
                if (!i.nframes) std::fputc('-', o);
                for (int k = 0; k < i.nframes && k < 3; k++) std::fprintf(o, "%s%llx", k ? "," : "", (unsigned long long)i.frames[k]);
                std::fputc(' ', o);
                if (!i.host[0]) std::fputc('-', o);
                for (int k = 0; k < kHostFrames && i.host[k]; k++) std::fprintf(o, "%s%llx", k ? "," : "", (unsigned long long)i.host[k]);
                std::fputc('\n', o);
            }
        }
        std::vector<uint64_t> serials;
        for (const auto& [s, t] : objects) serials.push_back(s);
        std::sort(serials.begin(), serials.end());
        for (uint64_t s : serials) {
            const nvn_tex& t = objects[s];
            std::fprintf(o, "x %llu %ux%u", (unsigned long long)s, t.d.width, t.d.height);
            if (t.d.depth > 1) std::fprintf(o, "x%u", t.d.depth);
            std::fprintf(o, " f%#x t%d L%u s%d gpu=%llx\n", t.d.format, t.d.target, t.d.levels, t.d.samples, (unsigned long long)t.gpu);
        }
        std::sort(ids.begin(), ids.end());
        ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
        char b[256];
        for (uint32_t id : ids) {
            pool_brief(id, b, sizeof b);
            std::fprintf(o, "t %u %s\n", id, b);
        }
        std::sort(programs.begin(), programs.end());
        programs.erase(std::unique(programs.begin(), programs.end()), programs.end());
        for (uint64_t s : programs) {
            shader_brief(s, b, sizeof b);
            std::fprintf(o, "p %llu %s\n", (unsigned long long)s, b);
        }
    }
};

void write_frame(Frame f) {
    os_mkdir("dlist");
    char path[64];
    std::snprintf(path, sizeof path, "dlist/%llu.txt", (unsigned long long)f.present);
    Writer w;
    w.o = std::fopen(path, "w");
    if (w.o) {
        std::fprintf(w.o, "dlist 1 present %llu\n", (unsigned long long)f.present);
        for (size_t i = 0; i < f.subs.size(); i++) {
            std::fprintf(w.o, "s %zu q%llx\n", i, (unsigned long long)f.subs[i].first);
            w.hashes = i < f.ubo_hashes.size() ? &f.ubo_hashes[i] : nullptr, w.hash_at = 0;
            for (const List* l : f.subs[i].second) w.list(l, 0);
        }
        w.tables();
        std::fclose(w.o);
        logf("dlist: present %llu: %zu submissions, %llu lists (%llu not captured), %llu draws, %llu dispatches, %llu commands "
             "not run, written to %s",
             (unsigned long long)f.present, f.subs.size(), (unsigned long long)w.lists, (unsigned long long)w.uncaptured,
             (unsigned long long)w.draws, (unsigned long long)w.dispatches, (unsigned long long)w.not_run, path);
    } else {
        logf("dlist: %s could not be written", path);
    }
    for (auto& [q, ls] : f.subs)
        for (List* l : ls) list_unref(l);
}

}  // namespace

bool dlist_enabled() {
    const Window& w = window();
    return w.from.load(std::memory_order_relaxed) >= 0 || w.after_anchor >= 0 || view_from.load(std::memory_order_relaxed) >= 0;
}

void dlist_begin(List* l) {
    if (l->packet || l->dl || !dlist_enabled()) return;
    const uint64_t n = present_count();
    if (!recording(n)) return;
    if (!armed.load(std::memory_order_relaxed)) arm(true);
    l->dl = new DlCap;
}

void dlist_put(List* l, uint32_t kind, const void* rec, size_t n, const void* extra, size_t extra_n) {
    DlCap* c = l->dl;
    if (!c) return;
    note_issuer(*c);
    note_textures(*c, kind, static_cast<const uint8_t*>(rec));
    c->cur = (uint32_t)c->buf.size();
    append(*c, kind, rec, n, extra, extra_n);
}

void dlist_packet(List* l, const List* packet) {
    DlCap* c = l->dl;
    if (!c) return;
    note_issuer(*c);
    const DlPacket r{packet->serial, packet->info.kind, packet->info.load_kind, 0, packet->info.lr};
    c->cur = (uint32_t)c->buf.size();
    c->pkt_at.clear();
    append(*c, DL_PACKET, &r, sizeof r);
    const uint8_t* data = packet->pkt.data();
    const size_t size = packet->pkt.size();
    for (size_t at = 0; at + sizeof(PktHdr) <= size;) {
        PktHdr h;
        std::memcpy(&h, data + at, sizeof h);
        const size_t step = sizeof h + ((h.size + 7) & ~(size_t)7);
        if (at + step > size) break;
        note_textures(*c, h.kind, data + at + sizeof h);
        c->pkt_at.push_back((uint32_t)c->buf.size());
        append(*c, h.kind, data + at + sizeof h, h.size);
        at += step;
    }
    append(*c, DL_END, nullptr, 0);
}

void dlist_call(List* l, const List* callee) {
    DlCap* c = l->dl;
    if (!c) return;
    note_issuer(*c);
    c->cur = (uint32_t)c->buf.size();
    append(*c, DL_CALL, &callee, sizeof callee);
}

void dlist_replay_at(List* l, size_t k) {
    DlCap* c = l->dl;
    if (c && k < c->pkt_at.size()) c->cur = c->pkt_at[k];
}

void dlist_skip(List* l, const char* why) {
    DlCap* c = l->dl;
    if (!c || c->cur == UINT32_MAX || (!c->skips.empty() && c->skips.back().first == c->cur)) return;
    c->skips.emplace_back(c->cur, why);
}

void dlist_free(List* l) {
    delete l->dl;
    l->dl = nullptr;
}

void dlist_submit(uint64_t queue, const std::vector<List*>& lists) {
    const uint64_t n = present_count();
    if (!submitting(n)) return;
    std::lock_guard lk(frame_mu);
    if (frames_open.empty() || frames_open.back().present != n) frames_open.push_back(Frame{n, {}, {}});
    for (List* l : lists) list_ref(l);
    frames_open.back().subs.emplace_back(queue, lists);
    std::vector<uint32_t>& h = frames_open.back().ubo_hashes.emplace_back();
    for (const List* l : lists) ubo_hashes(l, h, 0);
}

void dlist_present(uint64_t n) {
    if (!dlist_enabled()) return;
    Window& w = window();
    if (w.after_anchor >= 0 && w.from.load(std::memory_order_relaxed) < 0 && shots_anchor_seen()) {
        w.from.store((int64_t)n + w.after_anchor, std::memory_order_relaxed);
        logf("dlist: the shots' anchor seen at present %llu: presents %lld to %lld are captured", (unsigned long long)n,
             (long long)n + w.after_anchor, (long long)n + w.after_anchor + w.frames - 1);
    }
    if (armed.load(std::memory_order_relaxed) != recording(n)) arm(recording(n));
    std::vector<Frame> done;
    {
        std::lock_guard lk(frame_mu);
        auto it = std::stable_partition(frames_open.begin(), frames_open.end(), [&](const Frame& f) { return f.present >= n; });
        done.assign(std::make_move_iterator(it), std::make_move_iterator(frames_open.end()));
        frames_open.erase(it, frames_open.end());
    }
    // (written beside the game: the lists are held until then; the viewer's frame is handed to it too, with its own references)
    for (Frame& f : done) {
        if ((int64_t)f.present == view_from.load(std::memory_order_relaxed)) {
            view_from.store(-1, std::memory_order_relaxed);
            dlview_frame(f);
        }
        std::thread(write_frame, std::move(f)).detach();
    }
}

void dlist_capture(int64_t present) {
    view_from.store(present, std::memory_order_relaxed);
}

const std::vector<uint8_t>* dlist_records(const List* l) { return l->dl ? &l->dl->buf : nullptr; }

void dlist_ubo_hashes(const std::vector<List*>& lists, std::vector<uint32_t>& out) {
    for (const List* l : lists) ubo_hashes(l, out, 0);
}

bool dlist_issuer(uint32_t id, DlIssuer& out) {
    std::lock_guard lk(issuer_mu);
    if (id >= issuers.size()) return false;
    const Issuer& i = issuers[id];
    out.libs = i.libs != 0;
    out.labels = i.labels;
    out.frames.assign(i.frames, i.frames + std::clamp(i.nframes, 0, 3));
    out.host.clear();
    for (int k = 0; k < kHostFrames && i.host[k]; k++) out.host.push_back(i.host[k]);
    return true;
}

}  // namespace hsd
