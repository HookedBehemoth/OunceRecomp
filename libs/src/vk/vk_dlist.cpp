// debug.dlist (vk_dlist.h, docs/dlist.md): the capture's records, its frames' submissions, and the file of each frame.
#include "guest/guest_Call.h"
#include "vk_Renderer.h"
#include "guest/guest_Memory.h"
#include "vk_Options.h"
#include "vk_dlist.h"
#include "vk_dlview.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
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
#include "vk_compute.h"
#include "vk_internal.h"
#include "vk_lists.h"
#include "vk_packet.h"
#include "vk_pool.h"
#include "vk_shader.h"
#include "vk_address_map.h"
#include "vk_PoolClass.h"

namespace vk {

constexpr int kHostFrames = 16;

struct DlCap {
    std::vector<uint8_t> buf;
    // (the issuer of its last record, as the host gave it, and its number)
    int nframes = -1;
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
    if (armed.exchange(on) != on) guest::KeepIssuers(on);
}

// ---- issuers: one table for the run, numbered as first seen
struct Issuer {
    std::vector<std::string> labels;   // (innermost first)
    uint64_t frames[3]{};
    int nframes = 0;
    uint64_t host[kHostFrames]{};
};
std::mutex issuer_mu;
std::unordered_map<std::string, uint32_t> issuer_ids;
std::vector<Issuer> issuers;

uint32_t issuer_id(const DlCap& c) {
    std::string key(reinterpret_cast<const char*>(c.labels), sizeof c.labels);
    key.append(reinterpret_cast<const char*>(c.frames), sizeof c.frames);
    key.append(reinterpret_cast<const char*>(c.host), sizeof c.host);
    std::lock_guard lk(issuer_mu);
    auto [it, made] = issuer_ids.try_emplace(std::move(key), (uint32_t)issuers.size());
    if (made) {
        Issuer i;
        i.nframes = c.nframes;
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
/// the libs function that recorded the command, past nn::gfx and the renderer)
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
    int nframes = 3;
    const char* labels[4]{};
    uint64_t frames[3]{};
    guest::CopyIssuers(labels, frames, &nframes);
    uint64_t host[kHostFrames]{};
    host_frames(host);
    // (the guest's frames are where the game last entered the host: kept, they name the game's caller)
    if (nframes == c.nframes && !std::memcmp(labels, c.labels, sizeof labels) && !std::memcmp(frames, c.frames, sizeof frames) &&
        !std::memcmp(host, c.host, sizeof host))
        return;
    std::memcpy(c.host, host, sizeof host);
    c.nframes = nframes;
    std::memcpy(c.labels, labels, sizeof labels);
    std::memcpy(c.frames, frames, sizeof frames);
    const uint32_t id = issuer_id(c);
    if (id == c.issuer) return;
    c.issuer = id;
    append(c, DL_ISSUER, &id, sizeof id);
}

void tex(List* l, uint32_t slot, const vk::Texture* t) {
    if (!t) return;
    DlTex r{};
    r.slot = slot, r.t = t->MakeKeptCopy();
    l->hold(*t);   // (its image, as long as the capture)
    append(*l->dl, DL_TEX, &r, sizeof r);
}
/// The texture objects a command names, as records before it (the objects are the game's, changed later)
void note_textures(List* l, uint32_t kind, const uint8_t* p) {
    switch (kind) {
    case CMD_SET_RENDER_TARGETS: {
        const auto r = pkt_get<PSetRT>(p);
        for (int i = 0; i < r.n && i < 8; i++) tex(l, (uint32_t)i, r.color[i]);
        tex(l, 8, r.depth);
        break;
    }
    case CMD_COPY_BUFFER_TO_TEXTURE:
    case CMD_COPY_TEXTURE_TO_BUFFER: tex(l, 0, pkt_get<PCopyBT>(p).tex); break;
    case CMD_COPY_TEXTURE_TO_TEXTURE: {
        const auto r = pkt_get<PCopyTT>(p);
        tex(l, 0, r.src), tex(l, 1, r.dst);
        break;
    }
    case CMD_CLEAR_TEXTURE: tex(l, 0, pkt_get<PClearTex>(p).tex); break;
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
constexpr size_t kUboMax = 64 * 1024;   // (a uniform block's bytes kept: at most)
/// A uniform block's bytes as they are now (the game wrote them before submitting); false when unreadable
bool ubo_read(uint64_t addr, uint64_t size, std::vector<uint8_t>& b) {
    b.resize((size_t)std::min<uint64_t>(size, kUboMax));
    return addr && !b.empty() && vk::ReadMemory(addr, b.data(), b.size());
}
/// Each record of a captured list, its calls' as they come, in the order the writer reads them: f(kind, payload)
template <class F>
void each_record(const List* l, F&& f, int depth) {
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
            if (depth < 8) each_record(pkt_get<const List*>(p), f, depth + 1);
        } else {
            f(h.kind, p);
        }
    }
}
/// The uniform blocks a captured list binds, in the order the writer reads them: f(addr, size)
template <class F>
void each_ubo(const List* l, F&& f, int depth) {
    each_record(l, [&](uint32_t kind, const uint8_t* p) {
        if (kind == CMD_BIND_UNIFORM_BUFFER) {
            const auto r = pkt_get<PBindBuf>(p);
            f(r.addr, r.size);
        }
    }, depth);
}
/// The handles of a deferred handle bind as the game's array holds them now (at the submission, as the renderer reads them)
void deferred_handles(const PBindHandles& r, uint64_t* out) {
    for (int k = 0; k < std::clamp(r.n, 0, 32); k++) {
        const void* at = reinterpret_cast<const void*>(static_cast<uintptr_t>(r.src + 8ull * k));
        out[k] = 0;
        if (guest::GetMemory().Contains(reinterpret_cast<uintptr_t>(at), 8)) std::memcpy(&out[k], at, 8);
    }
}
std::mutex frame_mu;
std::vector<Frame> frames_open;

// ---- the file (docs/dlist.md): "HSDLIST\0", then records framed as the capture's (PktHdr, payload, 8-byte aligned): the
// frame, the uniform blocks' bytes, each submission's lists with their records as captured, then the tables. ounce
// (ounce/builder/src/dlist_bin.rs) reads it and mirrors these kinds and the packets' layouts (asserted below).
enum : uint32_t {
    DLF_FRAME = 96,   // {u32 version, pad; u64 present; u64 base, size[4]: the program, the heap, the virtual heap, the system's part}
    DLF_SUB,          // {u64 queue}: a submission; its lists follow
    DLF_LIST,         // {u32 serial, kind, load_kind, captured; u64 pass_key}: a list, its records, DL_END
    DLF_SKIP,         // why the renderer did not run the record (or list, packet) before it: text
    DLF_UBO,          // {u64 addr, size; u32 blob, pad}: after a uniform bind, each block's bytes at the submission
    DLF_HANDLES,      // u64[n]: after a deferred handle bind, the handles the game's array held at the submission
    DLF_TEXOBJ,       // {u32 slot, pad; u64 serial}: a texture object the next command names (the capture's DL_TEX)
    DLF_BLOB,         // {u32 index, pad}, bytes: a uniform block's bytes, or a DLF_MEMORY range's
    DLF_ISSUER,       // {u32 id, libs (1: every command is libs'; 0 in older captures), nlabels, nframes, nhost, pad}, u64 frames[], u64 host[], labels NUL-terminated
    DLF_OBJ,          // DlObj: a texture object named
    DLF_POOLTEX,      // {u32 id, pad}, text: a texture of the pool, as pool_brief gives it
    DLF_PROG,         // {u64 serial, key; u32 nstages, kind (0 unknown, 1 graphics, 2 compute)}, DlStageUse[n], text
    DLF_MEMORY,       // DlMemory: indices, vertices, storage buffers and indirect arguments the frame's commands read
};
constexpr uint32_t kFileVersion = 5;
static_assert(sizeof(DlMemory) == 24 && offsetof(DlMemory, blob) == 16 && offsetof(DlMemory, missing) == 20);
struct DlList { uint32_t serial, kind, load_kind, captured; uint64_t pass_key; };
struct DlUbo { uint64_t addr, size; uint32_t blob, pad; };
struct DlObj { uint64_t serial, gpu; uint32_t width, height, depth, format; int32_t target; uint32_t levels; int32_t samples, pad; };
struct DlProg { uint64_t serial, key; uint32_t nstages, kind; };

// (what ounce reads of the records, at these places)
static_assert(CMD_BARRIER == 3 && CMD_SET_RENDER_TARGETS == 18 && CMD_BIND_PROGRAM == 22 && CMD_BIND_UNIFORM_BUFFER == 38 &&
              CMD_PUSH_CONSTANTS == 46 && CMD_DISPATCH_COMPUTE_INDIRECT == 52 && DL_ISSUER == 64 && DL_TEX == 68);
static_assert(offsetof(PCopyBT, region) == 32 && offsetof(PCopyTT, sr) == 48 && offsetof(PCopyTT, dr) == 72 && offsetof(PClearTex, region) == 24 &&
              offsetof(PClearTex, mask) == 64 && sizeof(PClearColor) == 24);
static_assert(offsetof(PSetRT, color) == 8 && offsetof(PSetRT, cview) == 72 && offsetof(PSetRT, has_cview) == 200 && offsetof(PSetRT, depth) == 208 &&
              offsetof(PSetRT, dview) == 216 && offsetof(PSetRT, has_dview) == 232);   // (the views' own fields: vk_TextureView.h)
static_assert(offsetof(PBindProg, serial) == 8 && offsetof(PBindProg, stages) == 16);
static_assert(sizeof(PBindHandles) == 24 && offsetof(PBindHandles, src) == 16 && sizeof(PPushConst) == 12 &&
              sizeof(PUpdateUb) == 16 && sizeof(PViewports) == 8 && sizeof(PSlice) == 8 && sizeof(nn::gfx::BufferRange) == 16);
static_assert(offsetof(PDrawElements, ibuf) == 24 && offsetof(PDrawIndirect, ibuf) == 24 && offsetof(PDrawMesh, indirect) == 24 && sizeof(DlPacket) == 16 &&
              offsetof(PCond, addr) == 8 && offsetof(PEvent, value) == 12);
static_assert(sizeof(nn::gfx::BlendTargetState) == 8 && offsetof(nn::gfx::BlendTargetState, colorEquation) == 5 && sizeof(nn::gfx::ColorState) == 4 &&
              sizeof(nn::gfx::DepthStencilTestState) == 8 && offsetof(nn::gfx::DepthStencilTestState, back) == 6 && sizeof(nn::gfx::PolygonState) == 4 &&
              sizeof(nn::gfx::MultisampleState) == 4 && offsetof(nn::gfx::VertexAttribState, offset) == 2 && sizeof(nn::gfx::VertexStreamState) == 8);

/// One frame's file
struct Writer {
    std::vector<uint8_t> out;
    const DlFrame* frame = nullptr;
    const std::vector<uint32_t>* blobs = nullptr;   // (this submission's uniform blocks', in record order)
    size_t blob_at = 0;
    const std::vector<uint64_t>* handles = nullptr;   // (this submission's deferred handles, in record order)
    size_t handle_at = 0;
    uint32_t next_blob() { return blobs && blob_at < blobs->size() ? (*blobs)[blob_at++] : UINT32_MAX; }
    uint64_t draws = 0, dispatches = 0, lists = 0, uncaptured = 0, not_run = 0;
    std::vector<uint32_t> issuers_used;
    std::unordered_map<uint64_t, vk::Texture> objects;   // (by serial)
    std::vector<uint32_t> ids;                        // (texture ids bound by handle)
    std::vector<ProgramRef> programs;                 // (bound; by serial once sorted)

    void put(uint32_t kind, const void* rec, size_t n, const void* extra = nullptr, size_t extra_n = 0) {
        const size_t at = out.size(), total = n + extra_n, padded = (total + 7) & ~(size_t)7;
        out.resize(at + sizeof(PktHdr) + padded);
        const PktHdr h{kind, (uint32_t)total};
        std::memcpy(out.data() + at, &h, sizeof h);
        if (n) std::memcpy(out.data() + at + sizeof h, rec, n);
        if (extra_n && extra) std::memcpy(out.data() + at + sizeof h + n, extra, extra_n);
    }
    void skip(const char* why) {
        if (why) put(DLF_SKIP, why, std::strlen(why));
    }
    void ubo(uint64_t addr, uint64_t size) {
        const DlUbo u{addr, size, next_blob(), 0};
        put(DLF_UBO, &u, sizeof u);
    }

    void record(uint32_t kind, const uint8_t* p, uint32_t size) {
        put(kind, p, size);
        switch (kind) {
        case CMD_BIND_UNIFORM_BUFFER: {
            const auto r = pkt_get<PBindBuf>(p);
            ubo(r.addr, r.size);
            break;
        }
        case CMD_BIND_TEXTURES:
        case CMD_BIND_IMAGES: {
            const auto r = pkt_get<PBindHandles>(p);
            const int n = std::clamp(r.n, 0, 32);
            uint64_t hs[32]{};
            if (r.src) {   // (deferred: as the game's array held it at the submission)
                for (int k = 0; k < n; k++) hs[k] = handles && handle_at < handles->size() ? (*handles)[handle_at++] : 0;
                put(DLF_HANDLES, hs, 8 * (size_t)n);
            } else {
                std::memcpy(hs, p + sizeof r, 8 * (size_t)n);
            }
            for (int k = 0; k < n; k++)
                if (hs[k]) ids.push_back((uint32_t)hs[k] & 0xFFFFF);
            break;
        }
        case CMD_BIND_PROGRAM: {
            const auto r = pkt_get<PBindProg>(p);
            if (r.prog) programs.emplace_back(r.prog);
            break;
        }
        case CMD_DRAW_ARRAYS:
        case CMD_DRAW_ELEMENTS:
        case CMD_DRAW_INDIRECT:
        case CMD_DRAW_MESH: draws++; break;
        case CMD_DISPATCH_COMPUTE:
        case CMD_DISPATCH_COMPUTE_INDIRECT: dispatches++; break;
        default: break;
        }
    }

    /// A list's records; after each that the renderer did not run, its reason (after a call's list record)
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
            case DL_ISSUER:
                issuers_used.push_back(pkt_get<uint32_t>(p));
                put(h.kind, p, h.size);
                break;
            case DL_PACKET:
                put(h.kind, p, h.size);
                skip(why_at(rec));
                break;
            case DL_END: put(DL_END, nullptr, 0); break;
            case DL_CALL:
                if (depth < 8) list(pkt_get<const List*>(p), depth + 1, why_at(rec));
                break;
            case DL_TEX: {
                const auto r = pkt_get<DlTex>(p);
                const uint64_t s[2] = {r.slot, r.t.GetSerial()};
                put(DLF_TEXOBJ, s, sizeof s);
                objects.try_emplace(r.t.GetSerial(), r.t);
                break;
            }
            default: {
                record(h.kind, p, h.size);
                const char* why = why_at(rec);
                if (why) not_run++;
                skip(why);
                break;
            }
            }
        }
    }
    void list(const List* l, int depth, const char* why = nullptr) {
        lists++;
        const DlList r{l->serial, l->kind(), (uint32_t)l->info.loadKind, l->dl != nullptr, l->info.kind == ListKind::Job ? l->pass_key() : 0};
        put(DLF_LIST, &r, sizeof r);
        if (why) not_run++;
        skip(why);
        if (l->dl) records(*l->dl, depth);
        else uncaptured++;
        put(DL_END, nullptr, 0);
    }
    void tables() {
        std::sort(issuers_used.begin(), issuers_used.end());
        issuers_used.erase(std::unique(issuers_used.begin(), issuers_used.end()), issuers_used.end());
        {
            std::lock_guard lk(issuer_mu);
            for (uint32_t id : issuers_used) {
                if (id >= issuers.size()) continue;
                const Issuer& i = issuers[id];
                uint32_t nhost = 0;
                while (nhost < (uint32_t)kHostFrames && i.host[nhost]) nhost++;
                const uint32_t nframes = (uint32_t)std::clamp(i.nframes, 0, 3);
                std::vector<uint8_t> b(24 + 8 * (nframes + nhost));
                const uint32_t hd[6] = {id, 1, (uint32_t)i.labels.size(), nframes, nhost, 0};
                std::memcpy(b.data(), hd, sizeof hd);
                std::memcpy(b.data() + 24, i.frames, 8 * nframes);
                std::memcpy(b.data() + 24 + 8 * nframes, i.host, 8 * nhost);
                for (const std::string& s : i.labels) b.insert(b.end(), s.c_str(), s.c_str() + s.size() + 1);
                put(DLF_ISSUER, b.data(), b.size());
            }
        }
        std::vector<uint64_t> serials;
        for (const auto& [s, t] : objects) serials.push_back(s);
        std::sort(serials.begin(), serials.end());
        for (uint64_t s : serials) {
            const vk::Texture& t = objects[s];
            const DlObj o{s, t.GetGpuAddress(), t.GetShape().width, t.GetShape().height, t.GetShape().depth, (uint32_t)t.GetFormat(), (int)t.GetTarget(), t.GetShape().levels, t.GetShape().samples, 0};
            put(DLF_OBJ, &o, sizeof o);
        }
        std::sort(ids.begin(), ids.end());
        ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
        char b[256];
        for (uint32_t id : ids) {
            pool_brief(id, b, sizeof b);
            const uint64_t hd = id;
            put(DLF_POOLTEX, &hd, sizeof hd, b, std::strlen(b));
        }
        std::sort(programs.begin(), programs.end(), [](const ProgramRef& x, const ProgramRef& y) { return x->serial < y->serial; });
        programs.erase(std::unique(programs.begin(), programs.end(), [](const ProgramRef& x, const ProgramRef& y) { return x.get() == y.get(); }), programs.end());
        for (const ProgramRef& prog : programs) {
            const vk::Program& s = *prog.get();
            std::vector<DlStageUse> uses;
            DlProg r{s.serial, 0, 0, 0};
            DlStageUse cu;
            if (shader_uses(s, uses)) {
                r.kind = 1;
                shader_brief(s, b, sizeof b);
            } else if (compute_uses(s, cu, r.key)) {
                r.kind = 2, uses.push_back(cu);
                std::snprintf(b, sizeof b, "5:%016llx", (unsigned long long)r.key);
            } else {
                shader_brief(s, b, sizeof b);
            }
            r.nstages = (uint32_t)uses.size();
            std::vector<uint8_t> rec(sizeof r + sizeof(DlStageUse) * uses.size());
            std::memcpy(rec.data(), &r, sizeof r);
            if (!uses.empty()) std::memcpy(rec.data() + sizeof r, uses.data(), sizeof(DlStageUse) * uses.size());
            put(DLF_PROG, rec.data(), rec.size(), b, std::strlen(b));
        }
    }
};

void write_frame(Frame f) {
    os_mkdir("dlist");
    char path[64];
    std::snprintf(path, sizeof path, "dlist/%llu.bin", (unsigned long long)f.present);
    Writer w;
    w.frame = &f;
    uint64_t hd[10] = {kFileVersion, f.present};
    {   // (an address in a uniform block is compared by its offset in these, which does not change from run to run)
        guest::MemoryRange m[4];   // (the program, the heap, the system's part, the virtual heap)
        guest::GetMemory().CopyRanges(m, 4);
        const uint64_t ranges[8] = {m[0].base, m[0].size, m[1].base, guest::GetMemory().GetHeapCapacity(), m[3].base, m[3].size, m[2].base, m[2].size};
        std::memcpy(&hd[2], ranges, sizeof ranges);
    }
    w.put(DLF_FRAME, hd, sizeof hd);
    for (size_t i = 0; i < f.blobs.size(); i++) {
        const uint64_t ix = i;
        w.put(DLF_BLOB, &ix, sizeof ix, f.blobs[i].data(), f.blobs[i].size());
    }
    for (const DlMemory& m : f.memory) w.put(DLF_MEMORY, &m, sizeof m);
    for (size_t i = 0; i < f.subs.size(); i++) {
        w.put(DLF_SUB, &f.subs[i].first, sizeof f.subs[i].first);
        w.blobs = i < f.ubo_blobs.size() ? &f.ubo_blobs[i] : nullptr, w.blob_at = 0;
        w.handles = i < f.handles.size() ? &f.handles[i] : nullptr, w.handle_at = 0;
        for (const List* l : f.subs[i].second) w.list(l, 0);
    }
    w.tables();
    FILE* o = std::fopen(path, "wb");
    const bool ok = o && std::fwrite("HSDLIST", 1, 8, o) == 8 && std::fwrite(w.out.data(), 1, w.out.size(), o) == w.out.size();
    if (o) std::fclose(o);
    if (ok)
        logf("dlist: present %llu: %zu submissions, %llu lists (%llu not captured), %llu draws, %llu dispatches, %llu commands "
             "not run, %zu contents of uniform blocks and other memory, written to %s (%.1f MB)",
             (unsigned long long)f.present, f.subs.size(), (unsigned long long)w.lists, (unsigned long long)w.uncaptured,
             (unsigned long long)w.draws, (unsigned long long)w.dispatches, (unsigned long long)w.not_run, f.blobs.size(), path, (double)w.out.size() / 1048576.0);
    else
        logf("dlist: %s could not be written", path);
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
    note_textures(l, kind, static_cast<const uint8_t*>(rec));
    c->cur = (uint32_t)c->buf.size();
    append(*c, kind, rec, n, extra, extra_n);
}

void dlist_packet(List* l, const List* packet) {
    DlCap* c = l->dl;
    if (!c) return;
    note_issuer(*c);
    const DlPacket r{packet->serial, packet->kind(), (uint32_t)packet->info.loadKind};
    c->cur = (uint32_t)c->buf.size();
    c->pkt_at.clear();
    append(*c, DL_PACKET, &r, sizeof r);
    const uint8_t* data = packet->pkt.data();
    const size_t size = packet->pkt.size();
    l->programs.insert(l->programs.end(), packet->programs.begin(), packet->programs.end());
    for (size_t at = 0; at + sizeof(PktHdr) <= size;) {
        PktHdr h;
        std::memcpy(&h, data + at, sizeof h);
        const size_t step = sizeof h + ((h.size + 7) & ~(size_t)7);
        if (at + step > size) break;
        note_textures(l, h.kind, data + at + sizeof h);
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

namespace {

/// The place of these bytes in the frame's blobs, each distinct content once
uint32_t blob_of(Frame& f, const std::vector<uint8_t>& b) {
    uint64_t key = 14695981039346656037ull;
    size_t i = 0;
    for (; i + 8 <= b.size(); i += 8) {
        uint64_t w;
        std::memcpy(&w, b.data() + i, 8);
        key = (key ^ w) * 1099511628211ull;
        key ^= key >> 32;
    }
    for (; i < b.size(); i++) key = (key ^ b[i]) * 1099511628211ull;
    key ^= b.size() * 0x9E3779B97F4A7C15ull;
    auto [it, made] = f.blob_ids.try_emplace(key, (uint32_t)f.blobs.size());
    if (made) f.blobs.push_back(b);
    return it->second;
}

}  // namespace

/// The uniform blocks a frame's submissions bind, read once the frame is done (at the present after it): a list is
/// submitted while the game still runs later steps of the same frame, which can write a block it binds (e.g.
/// ubo_view_camera_write's c3 m21 in layer step 1), and the GPU reads the block after those; the copy is not written again
/// before the frame after the next. A block bound again in the frame is read once (uniform memory is mapped
/// write-combined, where a CPU read is slow, and a frame binds the same blocks thousands of times)
void read_ubos(Frame& f) {
    std::vector<uint8_t> b;
    std::unordered_map<uint64_t, std::pair<uint32_t, uint32_t>> read;
    for (const auto& sub : f.subs) {
        std::vector<uint32_t>& h = f.ubo_hashes.emplace_back();
        std::vector<uint32_t>& ix = f.ubo_blobs.emplace_back();
        for (const List* l : sub.second)
            each_ubo(l, [&](uint64_t addr, uint64_t size) {
                const uint64_t at = addr ^ size * 0x9E3779B97F4A7C15ull;
                if (auto it = read.find(at); it != read.end()) return void(h.push_back(it->second.first)), void(ix.push_back(it->second.second));
                if (!ubo_read(addr, size, b)) return void(h.push_back(0)), void(ix.push_back(UINT32_MAX));
                h.push_back(fnv_bytes(b.data(), b.size()));
                ix.push_back(blob_of(f, b));   // (the same block is bound by many draws)
                read.emplace(at, std::make_pair(h.back(), ix.back()));
            }, 0);
    }
}

namespace {

/// What a frame's draws and dispatches read besides the uniform blocks, found from the state their records leave
struct MemoryReads {
    static constexpr uint64_t kStorageMax = 64 * 1024;          // (kept of a storage buffer, from its start)
    static constexpr uint64_t kRangeMax = 8ull << 20;           // (of one draw's indices, or of one vertex stream)
    static constexpr uint64_t kFrameMax = 96ull << 20;          // (of a frame)
    static constexpr int kIndirectDraws = 256;                  // (the draws of an indirect one whose vertices are looked for)
    struct Range { uint64_t addr, end; };
    struct IndexKey {
        uint64_t addr;
        int count, type, restart;
        bool operator==(const IndexKey&) const = default;
    };
    struct IndexHash {
        size_t operator()(const IndexKey& k) const {
            return (size_t)((k.addr ^ (uint64_t)(uint32_t)k.count << 40 ^ (uint64_t)k.type << 38 ^ (uint64_t)k.restart << 37) * 0x9E3779B97F4A7C15ull);
        }
    };
    struct Span { uint32_t lo = UINT32_MAX, hi = 0; };   // (the least and greatest index; none: lo > hi)
    struct Uses {
        bool known = false;
        std::vector<DlStageUse> stages;
    };

    std::vector<Range> ranges;
    std::unordered_map<IndexKey, Span, IndexHash> spans;
    std::unordered_map<const vk::Program*, Uses> uses;
    std::vector<uint8_t> scratch;

    // (the state)
    nn::gfx::VertexAttribState attribs[16]{};
    nn::gfx::VertexStreamState streams[16]{};
    nn::gfx::BufferRange buffers[16]{};
    PBindBuf storage[8][16]{};
    const vk::Program* graphics = nullptr;
    const vk::Program* compute = nullptr;
    bool restart = false;

    const Uses& uses_of(const vk::Program* p) {
        auto [it, made] = uses.try_emplace(p);
        if (made && p) {
            DlStageUse one;
            uint64_t key = 0;
            if (shader_uses(*p, it->second.stages)) it->second.known = true;
            else if (compute_uses(*p, one, key)) it->second.known = true, it->second.stages.push_back(one);
        }
        return it->second;
    }
    static bool readable(uint64_t addr) {
        uint64_t base, size;
        uint32_t flags;
        vk::PoolClass cls;
        return memory_pool_class(addr, base, size, flags, cls) && cls != vk::PoolClass::Vram;
    }
    void add(uint64_t addr, uint64_t size, uint64_t most = kRangeMax) {
        if (addr && size) ranges.push_back({addr, addr + std::min(size, most)});
    }

    /// The storage buffers the program's stages read or write (its slots unknown: every one bound)
    void add_storage(const vk::Program* p, bool is_compute) {
        const Uses& u = uses_of(p);
        for (int stage = 0; stage < 8; stage++) {
            uint32_t slots = !u.known && (stage == 5) == is_compute ? 0xffffu : 0u;
            for (const DlStageUse& s : u.stages)
                if (s.stage == stage) slots |= s.ssbo;
            for (int i = 0; i < 16; i++)
                if (slots >> i & 1) add(storage[stage][i].addr, storage[stage][i].size, kStorageMax);
        }
    }
    Span span_of(uint64_t addr, int count, int type) {
        const auto [it, made] = spans.try_emplace(IndexKey{addr, count, type, restart});
        Span& s = it->second;
        const uint32_t unit = type == 0 ? 1 : type == 1 ? 2 : 4;
        const uint64_t bytes = std::min<uint64_t>((uint64_t)count * unit, kRangeMax);
        if (!made || !readable(addr)) return s;
        scratch.resize(bytes);
        if (!vk::ReadMemory(addr, scratch.data(), bytes)) return s;
        const uint32_t none = unit == 1 ? 0xffu : unit == 2 ? 0xffffu : UINT32_MAX;
        for (uint64_t i = 0; i + unit <= bytes; i += unit) {
            uint32_t v = 0;
            std::memcpy(&v, scratch.data() + i, unit);
            if (restart && v == none) continue;
            s.lo = std::min(s.lo, v), s.hi = std::max(s.hi, v);
        }
        return s;
    }
    /// The vertices lo to hi (from base on) of the streams the vertex stage's attributes are in, and the instances' values
    void add_vertices(Span s, int64_t base, int64_t base_instance, int64_t instances) {
        if (s.lo > s.hi) return;
        const Uses& u = uses_of(graphics);
        uint32_t loaded = u.known ? 0u : 0xffffu;
        for (const DlStageUse& stage : u.stages)
            if (stage.stage == 0) loaded |= stage.attrs;
        uint32_t reach[16]{};   // (of a stream: the end of its last attribute in a vertex, the widest format's 16 bytes)
        for (int i = 0; i < 16; i++)
            if ((loaded >> i & 1) && attribs[i].format && attribs[i].stream < 16)
                reach[attribs[i].stream] = std::max(reach[attribs[i].stream], attribs[i].offset + 16u);
        for (int i = 0; i < 16; i++) {
            const uint64_t stride = streams[i].stride, addr = buffers[i].address, size = buffers[i].size;
            if (!reach[i] || !addr) continue;
            int64_t first = base + s.lo, last = base + s.hi;
            if (streams[i].divisor) first = base_instance, last = base_instance + (std::max<int64_t>(instances, 1) - 1) / streams[i].divisor;
            if (first < 0 || last < first) continue;
            const uint64_t from = (uint64_t)first * stride, to = std::min<uint64_t>((uint64_t)last * stride + std::max<uint64_t>(stride, reach[i]), size);
            if (from < to) add(addr + from, to - from);
        }
    }
    void add_indexed(uint64_t indices, int type, int count, int64_t base, int64_t base_instance, int64_t instances) {
        if (!indices || count <= 0) return;
        add(indices, (uint64_t)count * (type == 0 ? 1 : type == 1 ? 2 : 4));
        add_vertices(span_of(indices, count, type), base, base_instance, instances);
    }
    void add_indirect(const PDrawIndirect& r) {
        const uint32_t words = r.indexed ? 5 : 4;
        const uint64_t stride = r.stride > 0 ? (uint64_t)r.stride : words * 4;
        const int draws = std::clamp(r.max_draws, 1, kIndirectDraws);
        add(r.indirect, stride * (uint64_t)(draws - 1) + words * 4);
        add(r.count_addr, 4);
        for (int i = 0; i < draws; i++) {
            uint32_t a[5]{};
            const uint64_t at = r.indirect + stride * (uint64_t)i;
            if (!r.indirect || !readable(at) || !vk::ReadMemory(at, a, words * 4)) return;
            if (!a[0] || !a[1] || a[0] > INT32_MAX) continue;
            if (r.indexed) add_indexed(r.ibuf + (uint64_t)a[2] * (r.itype == 0 ? 1 : r.itype == 1 ? 2 : 4), r.itype, (int)a[0], (int32_t)a[3], a[4], a[1]);
            else add_vertices({a[2], a[2] + a[0] - 1}, 0, a[3], a[1]);
        }
    }

    void record(uint32_t kind, const uint8_t* p) {
        const auto slice = [&](auto& to, bool whole) {
            const auto s = pkt_get<PSlice>(p);
            if (whole) std::fill(std::begin(to), std::end(to), std::decay_t<decltype(to[0])>{});
            for (int i = 0; i < std::clamp(s.n, 0, 16); i++)
                if (s.first + i >= 0 && s.first + i < 16) std::memcpy(&to[s.first + i], p + sizeof s + sizeof to[0] * (size_t)i, sizeof to[0]);
        };
        switch (kind) {
        case CMD_BIND_VERTEX_ATTRIBS: slice(attribs, true); break;
        case CMD_BIND_VERTEX_STREAMS: slice(streams, true); break;
        case CMD_BIND_VERTEX_BUFFERS: slice(buffers, false); break;
        case CMD_SET_PRIMITIVE_RESTART: restart = pkt_get<PRestart>(p).enable != 0; break;
        case CMD_BIND_STORAGE_BUFFER: {
            const auto r = pkt_get<PBindBuf>(p);
            if (r.stage >= 0 && r.stage < 8 && r.slot >= 0 && r.slot < 16) storage[r.stage][r.slot] = r;
            break;
        }
        case CMD_BIND_PROGRAM: {
            constexpr nn::gfx::ProgramStageBit kComputeStage = nn::gfx::ProgramStageBit::Compute;
            const auto r = pkt_get<PBindProg>(p);
            if (nn::util::HasAny(r.stages, kComputeStage)) compute = r.prog;
            if (nn::util::HasAny(r.stages, ~kComputeStage)) graphics = r.prog;
            break;
        }
        case CMD_DRAW_ARRAYS: {
            const auto r = pkt_get<PDrawArrays>(p);
            add_storage(graphics, false);
            if (r.count > 0 && r.first >= 0) add_vertices({(uint32_t)r.first, (uint32_t)(r.first + r.count - 1)}, 0, r.base_instance, r.instances);
            break;
        }
        case CMD_DRAW_ELEMENTS: {
            const auto r = pkt_get<PDrawElements>(p);
            add_storage(graphics, false);
            add_indexed(r.ibuf, r.itype, r.count, r.base_vertex, r.base_instance, r.instances);
            break;
        }
        case CMD_DRAW_INDIRECT:
            add_storage(graphics, false);
            add_indirect(pkt_get<PDrawIndirect>(p));
            break;
        case CMD_DRAW_MESH: {
            const auto r = pkt_get<PDrawMesh>(p);
            add_storage(graphics, false);
            add(r.indirect, 12);
            add(r.count_addr, 4);
            break;
        }
        case CMD_DISPATCH_COMPUTE: add_storage(compute, true); break;
        case CMD_DISPATCH_COMPUTE_INDIRECT:
            add_storage(compute, true);
            add(pkt_get<uint64_t>(p), 12);
            break;
        default: break;
        }
    }

    /// The ranges put together where they meet, and their bytes
    void read(Frame& f) {
        std::sort(ranges.begin(), ranges.end(), [](const Range& a, const Range& b) { return a.addr < b.addr; });
        uint64_t kept = 0;
        for (size_t i = 0; i < ranges.size();) {
            Range r = ranges[i++];
            while (i < ranges.size() && ranges[i].addr <= r.end) r.end = std::max(r.end, ranges[i++].end);
            DlMemory m{r.addr, r.end - r.addr};
            uint64_t base, size;
            uint32_t flags;
            vk::PoolClass cls;
            if (!memory_pool_class(r.addr, base, size, flags, cls)) m.missing = DlMemory::Missing::Unreadable;
            else if (cls == vk::PoolClass::Vram) m.missing = DlMemory::Missing::GpuOnly;
            else if (kept + m.size > kFrameMax) m.missing = DlMemory::Missing::FrameLimit;
            else {
                m.size = std::min(m.size, base + size - r.addr);
                scratch.resize(m.size);
                if (vk::ReadMemory(m.addr, scratch.data(), m.size)) m.blob = blob_of(f, scratch), kept += m.size;
                else m.missing = DlMemory::Missing::Unreadable;
            }
            f.memory.push_back(m);
        }
    }
};

/// The memory a frame's commands read, once the frame is done (as read_ubos)
void read_memory(Frame& f) {
    const auto t0 = std::chrono::steady_clock::now();
    MemoryReads reads;
    for (const auto& sub : f.subs)
        for (const List* l : sub.second) each_record(l, [&](uint32_t kind, const uint8_t* p) { reads.record(kind, p); }, 0);
    const auto t1 = std::chrono::steady_clock::now();
    reads.read(f);
    uint64_t bytes = 0, without = 0;
    for (const DlMemory& m : f.memory) (m.blob != UINT32_MAX ? bytes : without) += m.size;
    const auto ms = [](auto d) { return std::chrono::duration<double, std::milli>(d).count(); };
    logf("dlist: present %llu: %zu ranges of vertices, indices and storage buffers: %.1f MB kept, %.1f MB not (graphics memory, or past the frame's %.0f MB); %.1f ms to find, %.1f ms to read",
         (unsigned long long)f.present, f.memory.size(), (double)bytes / 1048576.0, (double)without / 1048576.0, (double)MemoryReads::kFrameMax / 1048576.0, ms(t1 - t0),
         ms(std::chrono::steady_clock::now() - t1));
}

}  // namespace

void dlist_submit(vk::NativeQueue* queue, const std::vector<List*>& lists) {
    const uint64_t n = present_count();
    if (!submitting(n)) return;
    std::lock_guard lk(frame_mu);
    if (frames_open.empty() || frames_open.back().present != n) frames_open.emplace_back().present = n;
    for (List* l : lists) list_ref(l);
    Frame& f = frames_open.back();
    f.subs.emplace_back(queue, lists);
    std::vector<uint64_t>& hs = f.handles.emplace_back();
    for (const List* l : lists)
        each_record(l, [&](uint32_t kind, const uint8_t* p) {
            if (kind != CMD_BIND_TEXTURES && kind != CMD_BIND_IMAGES) return;
            const auto r = pkt_get<PBindHandles>(p);
            if (!r.src) return;
            uint64_t v[32];
            deferred_handles(r, v);
            hs.insert(hs.end(), v, v + std::clamp(r.n, 0, 32));
        }, 0);
}

static std::atomic<bool> in_play{false};   // (vk::SetFirstInPlay)

void dlist_present(uint64_t n) {
    if (!dlist_enabled()) return;
    Window& w = window();
    // (@k: from the shots' anchor where a scenario sets it (shots_from=scenario), else from the first present in play)
    const bool scenario = vk::GetOptions().shots.origin == vk::ShotOrigin::Scenario;
    if (w.after_anchor >= 0 && w.from.load(std::memory_order_relaxed) < 0 && (scenario ? shots_anchor_seen() : in_play.load(std::memory_order_relaxed))) {
        w.from.store((int64_t)n + w.after_anchor, std::memory_order_relaxed);
        logf("dlist: %s seen at present %llu: presents %lld to %lld are captured", scenario ? "the shots' anchor" : "the first present in play",
             (unsigned long long)n, (long long)n + w.after_anchor, (long long)n + w.after_anchor + w.frames - 1);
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
        read_ubos(f);
        read_memory(f);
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
    std::vector<uint8_t> b;
    for (const List* l : lists)
        each_ubo(l, [&](uint64_t addr, uint64_t size) { out.push_back(ubo_read(addr, size, b) ? fnv_bytes(b.data(), b.size()) : 0); }, 0);
}

bool dlist_issuer(uint32_t id, DlIssuer& out) {
    std::lock_guard lk(issuer_mu);
    if (id >= issuers.size()) return false;
    const Issuer& i = issuers[id];
    out.labels = i.labels;
    out.frames.assign(i.frames, i.frames + std::clamp(i.nframes, 0, 3));
    out.host.clear();
    for (int k = 0; k < kHostFrames && i.host[k]; k++) out.host.push_back(i.host[k]);
    return true;
}

}  // namespace vk

void vk::SetFirstInPlay() { vk::in_play.store(true, std::memory_order_relaxed); }
