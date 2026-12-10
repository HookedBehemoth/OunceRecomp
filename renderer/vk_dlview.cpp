// The display-list viewer (vk_dlview.h, docs/dlist.md): its frame held, recorded again each present with the step, the
// mutes and the highlight, and the frame's tree for the overlay.
#include "vk_dlview.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <thread>
#include <unordered_map>

#if defined(__linux__)
#include <cxxabi.h>
#include <elf.h>
#include <fcntl.h>
#include <link.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "host.h"
#include "vk_draw.h"
#include "vk_internal.h"
#include "vk_lists.h"
#include "vk_packet.h"
#include "vk_pool.h"
#include "vk_shader.h"
#include "gpu_cmd_api.h"
#include "vk_list_api.h"

namespace hsd {

std::atomic<bool> dlview_armed{false};

namespace {

using clk = std::chrono::steady_clock;

enum State { Idle, Capturing, Held, Frozen };
std::atomic<int> state{Idle};
std::atomic<bool> close_asked{false};
int64_t target = -1;          // (the frame asked for: the presenting thread's)
int64_t apply_after = 0;      // (debug.dlist_view's +k: the settings' step, mutes and highlight from the k-th present held on)
int64_t close_after = 0;      // (its xn: closed at the n-th present held, the game going on)
DlFrame held;                 // (Held and Frozen: the frame, its lists referenced)
std::mutex mu;                // (ctl and model)
DlCtl ctl, scripted;   // (the overlay's; the settings')
std::shared_ptr<const DlModel> model;

// ---- the records of a captured list, one at a time
template <class F>
void each_record(const std::vector<uint8_t>& buf, F&& f) {
    for (size_t at = 0; at + sizeof(PktHdr) <= buf.size();) {
        PktHdr h;
        std::memcpy(&h, buf.data() + at, sizeof h);
        const size_t step = sizeof h + ((h.size + 7) & ~(size_t)7);
        if (at + step > buf.size()) break;
        f(h, buf.data() + at + sizeof h, buf.data() + at, step);
        at += step;
    }
}
bool is_action(uint32_t k) {
    switch (k) {
    case CMD_DRAW_ARRAYS: case CMD_DRAW_ELEMENTS: case CMD_DRAW_INDIRECT: case CMD_DRAW_MESH:
    case CMD_DISPATCH_COMPUTE: case CMD_DISPATCH_COMPUTE_INDIRECT:
    case CMD_CLEAR_COLOR: case CMD_CLEAR_DEPTH_STENCIL: case CMD_CLEAR_TEXTURE: case CMD_CLEAR_BUFFER:
    case CMD_COPY_BUFFER_TO_BUFFER: case CMD_COPY_BUFFER_TO_TEXTURE: case CMD_COPY_TEXTURE_TO_BUFFER: case CMD_COPY_TEXTURE_TO_TEXTURE:
    case CMD_UPDATE_UNIFORM_BUFFER: return true;
    default: return false;
    }
}
bool is_draw(uint32_t k) { return k == CMD_DRAW_ARRAYS || k == CMD_DRAW_ELEMENTS || k == CMD_DRAW_INDIRECT || k == CMD_DRAW_MESH; }
bool is_dispatch(uint32_t k) { return k == CMD_DISPATCH_COMPUTE || k == CMD_DISPATCH_COMPUTE_INDIRECT; }

// ---- the replay: each captured list recorded again into a new list, the step, mutes and highlight applied
struct Replay {
    const DlCtl& c;
    int64_t n = 0;              // (the next action's #n)
    const nvn_tex* rt = nullptr;      // (the first colour target now, as at the capture)
    bool cut = false;                 // (past the step's command)
    const nvn_tex* shown = nullptr;   // (the step's colour target: what the screen shows)
    int64_t skipped = 0, flats = 0;
    std::vector<std::pair<int64_t, int64_t>> runs;   // (the actions not run, as ranges)
    std::vector<uint8_t> scratch;

    bool muted(int64_t k) const {
        for (const auto& [a, b] : c.mute)
            if (k >= a && k <= b) return true;
        return false;
    }
    static DrawCmd draw_cmd(uint32_t kind, const uint8_t* p) {
        DrawCmd dc{};
        if (kind == CMD_DRAW_ARRAYS) {
            const auto r = pkt_get<PDrawArrays>(p);
            dc.kind = DrawCmd::Arrays, dc.prim = r.prim, dc.first = r.first, dc.count = r.count, dc.base_instance = r.base_instance, dc.instances = r.instances;
        } else if (kind == CMD_DRAW_ELEMENTS) {
            const auto r = pkt_get<PDrawElements>(p);
            dc.kind = DrawCmd::Elements, dc.indexed = true, dc.prim = r.prim, dc.itype = r.itype, dc.count = r.count;
            dc.base_vertex = r.base_vertex, dc.base_instance = r.base_instance, dc.instances = r.instances, dc.ibuf = r.ibuf;
        } else if (kind == CMD_DRAW_INDIRECT) {
            const auto r = pkt_get<PDrawIndirect>(p);
            dc.kind = DrawCmd::Indirect, dc.indexed = r.indexed != 0, dc.prim = r.prim, dc.itype = r.itype;
            dc.ibuf = r.ibuf, dc.indirect = r.indirect, dc.count_addr = r.count_addr, dc.max_draws = r.max_draws, dc.stride = r.stride;
        } else {
            dc.kind = DrawCmd::Mesh;
        }
        return dc;
    }
    /// A record with the texture objects it names as they were at the capture (the game's objects change later)
    const uint8_t* with_textures(uint32_t kind, const uint8_t* rec, size_t step, const DlTex* const slots[9]) {
        auto obj = [&](int s, const nvn_tex* t) -> const nvn_tex* { return t && slots[s] ? &slots[s]->t : t; };
        scratch.assign(rec, rec + step);
        uint8_t* p = scratch.data() + sizeof(PktHdr);
        switch (kind) {
        case CMD_SET_RENDER_TARGETS: {
            auto r = pkt_get<PSetRT>(p);
            for (int i = 0; i < r.n && i < 8; i++) r.color[i] = obj(i, r.color[i]);
            r.depth = obj(8, r.depth);
            std::memcpy(p, &r, sizeof r);
            break;
        }
        case CMD_COPY_BUFFER_TO_TEXTURE:
        case CMD_COPY_TEXTURE_TO_BUFFER: {
            auto r = pkt_get<PCopyBT>(p);
            r.tex = obj(0, r.tex);
            std::memcpy(p, &r, sizeof r);
            break;
        }
        case CMD_COPY_TEXTURE_TO_TEXTURE: {
            auto r = pkt_get<PCopyTT>(p);
            r.src = obj(0, r.src), r.dst = obj(1, r.dst);
            std::memcpy(p, &r, sizeof r);
            break;
        }
        case CMD_CLEAR_TEXTURE: {
            auto r = pkt_get<PClearTex>(p);
            r.tex = obj(0, r.tex);
            std::memcpy(p, &r, sizeof r);
            break;
        }
        default: return rec;
        }
        return scratch.data();
    }
    void records(List* d, const List* src, int depth) {
        const DlTex* slots[9]{};
        each_record(*dlist_records(src), [&](const PktHdr& h, const uint8_t* p, const uint8_t* rec, size_t step) {
            switch (h.kind) {
            case DL_ISSUER: case DL_PACKET: case DL_END: return;
            case DL_TEX: {
                const DlTex* t = reinterpret_cast<const DlTex*>(p);
                if (t->slot < 9) slots[t->slot] = t;
                return;
            }
            case DL_CALL: {
                List* callee = const_cast<List*>(pkt_get<const List*>(p));
                if (depth < 8 && dlist_records(callee)) {
                    List* cl = (List*)gpu_list_begin(&callee->info);
                    records(cl, callee, depth + 1);
                    gpu_list_end(cl);
                    void* const one = cl;
                    gpu_list_call(d, &one, 1);
                    gpu_list_released(cl);
                } else {
                    void* const one = callee;
                    gpu_list_call(d, &one, 1);
                }
                std::memset(slots, 0, sizeof slots);
                return;
            }
            default: break;
            }
            if (h.kind == CMD_SET_RENDER_TARGETS) {
                const PSetRT r = pkt_get<PSetRT>(p);
                rt = r.n > 0 && r.color[0] ? (slots[0] ? &slots[0]->t : r.color[0]) : nullptr;
            }
            bool skip = false, flat = false;
            if (is_action(h.kind)) {
                const int64_t k = n++;
                const bool draw = is_draw(h.kind);
                if ((draw || is_dispatch(h.kind)) && muted(k)) skip = true;
                if (cut) skip = true;
                if (c.step >= 0 && k == c.step) cut = true, shown = rt;
                flat = draw && k == c.hl && h.kind != CMD_DRAW_MESH;
                skipped += skip;
                if (skip) {
                    if (!runs.empty() && runs.back().second == k - 1) runs.back().second = k;
                    else runs.emplace_back(k, k);
                }
            }
            if (!skip) {
                const uint8_t* r = with_textures(h.kind, rec, step, slots);
                const uint32_t drawn = d->n_drawn;
                cmd_replay_packet(d, r, step);
                if (flat && d->n_drawn != drawn) draw_flat(d, draw_cmd(h.kind, p)), flats++;
            }
            std::memset(slots, 0, sizeof slots);
        });
    }
};

/// The buffers the frame's commands may write (storage buffers, cleared and copied ranges) in memory the CPU reaches: their
/// bytes after the frame ran, put back before each replay, so that what a frame carries to the next (an eye adaptation's
/// exposure, a simulation's step) does not run on present after present. Memory only the GPU reaches is not kept
struct Kept {
    uint64_t addr;
    std::vector<uint8_t> bytes;
};
std::vector<Kept> kept;
void keep_writes(const DlFrame& f) {
    std::vector<std::pair<uint64_t, uint64_t>> r;   // (address, end)
    std::vector<const List*> work;
    for (const auto& [q, ls] : f.subs) work.insert(work.end(), ls.begin(), ls.end());
    for (size_t i = 0; i < work.size() && i < 100000; i++) {
        const std::vector<uint8_t>* recs = dlist_records(work[i]);
        if (!recs) continue;
        each_record(*recs, [&](const PktHdr& h, const uint8_t* p, const uint8_t*, size_t) {
            if (h.kind == DL_CALL) work.push_back(pkt_get<const List*>(p));
            else if (h.kind == CMD_BIND_STORAGE_BUFFER) {
                const auto b = pkt_get<PBindBuf>(p);
                if (b.addr && b.size) r.emplace_back(b.addr, b.addr + b.size);
            } else if (h.kind == CMD_BIND_BUFFERS_DEFERRED) {
                const auto b = pkt_get<PBindBufsDef>(p);
                for (int k = 0; b.ssbo && k < std::clamp(b.n, 0, 16); k++) {
                    NVNbufferRange rg;
                    std::memcpy(&rg, p + sizeof b + sizeof rg * k, sizeof rg);
                    if (rg.address && rg.size) r.emplace_back(rg.address, rg.address + rg.size);
                }
            } else if (h.kind == CMD_CLEAR_BUFFER) {
                const auto b = pkt_get<PClearBuf>(p);
                if (b.dst && b.size) r.emplace_back(b.dst, b.dst + b.size);
            } else if (h.kind == CMD_COPY_BUFFER_TO_BUFFER) {
                const auto b = pkt_get<PCopyBB>(p);
                if (b.dst && b.size) r.emplace_back(b.dst, b.dst + b.size);
            }
        });
    }
    uint64_t other = 0;   // (in memory the CPU cannot write: only the GPU's copy, or the CPU's the GPU only reads)
    r.erase(std::remove_if(r.begin(), r.end(), [&](const auto& x) {
                const bool drop = !memory_one_copy(x.first, x.second - x.first);
                if (drop) other += x.second - x.first;
                return drop;
            }), r.end());
    std::sort(r.begin(), r.end());
    std::vector<std::pair<uint64_t, uint64_t>> merged;
    for (const auto& x : r)
        if (!merged.empty() && x.first <= merged.back().second) merged.back().second = std::max(merged.back().second, x.second);
        else merged.push_back(x);
    kept.clear();
    uint64_t bytes = 0, skipped = other;
    for (const auto& [a, e] : merged) {
        const uint64_t n = e - a;
        if (bytes + n > (512ull << 20)) {
            skipped += n;
            continue;
        }
        Kept k{a, std::vector<uint8_t>(n)};
        if (!nvn_gpu_read(a, k.bytes.data(), n)) {
            skipped += n;
            continue;
        }
        bytes += n;
        kept.push_back(std::move(k));
    }
    logf("dlist view: %zu ranges the frame may write kept (%.1f MB), put back before each present; %.1f MB not kept (only the GPU's copy, or memory the GPU only reads)",
         kept.size(), bytes / 1048576.0, skipped / 1048576.0);
}

/// The frame recorded again and submitted on one queue (the present's), in its order
/// The frame recorded again and submitted; the actions not run (their count, as ranges) and the step's colour target
const nvn_tex* replay(const DlFrame& f, uint64_t queue, const DlCtl& c, int64_t& skipped, std::string& runs) {
    Replay r{c};
    for (const auto& [q, lists] : f.subs) {
        std::vector<void*> out;
        std::vector<List*> made;
        for (List* l : lists) {
            if (!dlist_records(l)) {
                out.push_back(l);
                continue;
            }
            List* d = (List*)gpu_list_begin(&l->info);
            r.records(d, l, 0);
            gpu_list_end(d);
            out.push_back(d), made.push_back(d);
        }
        gpu_submit(queue, out.data(), (uint32_t)out.size());
        for (List* d : made) gpu_list_released(d);
    }
    skipped = r.skipped;
    runs.clear();
    for (const auto& [a, b] : r.runs) {
        if (runs.size() > 200) {
            runs += " ...";
            break;
        }
        char t[48];
        std::snprintf(t, sizeof t, a == b ? " #%lld" : " #%lld-#%lld", (long long)a, (long long)b);
        runs += t;
    }
    return r.shown;
}

// ---- the executable's functions, for the issuers' host frames (Linux: its symbol table)
struct HostNames {
    std::map<uint64_t, std::string> fns;
    bool loaded = false;
    void load() {
        loaded = true;
#if defined(__linux__)
        const int fd = open("/proc/self/exe", O_RDONLY | O_CLOEXEC);
        if (fd < 0) return;
        struct stat st;
        if (fstat(fd, &st) != 0 || st.st_size < (off_t)sizeof(Elf64_Ehdr)) return (void)close(fd);
        void* m = mmap(nullptr, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
        close(fd);
        if (m == MAP_FAILED) return;
        const uint8_t* b = (const uint8_t*)m;
        const size_t size = (size_t)st.st_size;
        const auto* eh = (const Elf64_Ehdr*)b;
        if (std::memcmp(eh->e_ident, ELFMAG, SELFMAG) || eh->e_ident[EI_CLASS] != ELFCLASS64 || eh->e_shoff + (uint64_t)eh->e_shnum * sizeof(Elf64_Shdr) > size)
            return (void)munmap(m, size);
        const auto* sh = (const Elf64_Shdr*)(b + eh->e_shoff);
        for (int i = 0; i < eh->e_shnum; i++) {
            if (sh[i].sh_type != SHT_SYMTAB || sh[i].sh_link >= eh->e_shnum) continue;
            const Elf64_Shdr& strs = sh[sh[i].sh_link];
            if (sh[i].sh_offset + sh[i].sh_size > size || strs.sh_offset + strs.sh_size > size) continue;
            const auto* syms = (const Elf64_Sym*)(b + sh[i].sh_offset);
            const char* names = (const char*)(b + strs.sh_offset);
            for (size_t k = 0; k < sh[i].sh_size / sizeof(Elf64_Sym); k++) {
                const Elf64_Sym& s = syms[k];
                if (ELF64_ST_TYPE(s.st_info) != STT_FUNC || !s.st_value || s.st_name >= strs.sh_size) continue;
                const char* n = names + s.st_name;
                if (!std::strncmp(n, "f_", 2) || std::strstr(n, ".f_")) continue;   // (the lifted game)
                int status = 0;
                char* dm = abi::__cxa_demangle(n, nullptr, nullptr, &status);
                std::string name = status == 0 && dm ? dm : n;
                std::free(dm);
                if (const size_t paren = name.find('('); paren != std::string::npos && paren > 0) name.resize(paren);
                fns.emplace(s.st_value, std::move(name));
            }
        }
        munmap(m, size);
#endif
    }
    const std::string* at(uint64_t a) const {
        auto it = fns.upper_bound(a > 0 ? a - 1 : 0);
        if (it == fns.begin()) return nullptr;
        return &std::prev(it)->second;
    }
};
HostNames host_names;

/// The NVN procs', the renderer's and the capture's own frames: not who issued the command (as ounce dlist)
bool plumbing(const std::string& f) {
    static const char* const P[] = {"hsd::", "gpu_", "hr_nvn", "nvn", "Nvn", "call_", "dlist", "renderer_", "rx_", "backtrace", "hos_",
                                    "(anonymous namespace)::call", "std::", "__"};
    for (const char* p : P)
        if (!f.compare(0, std::strlen(p), p)) return true;
    return false;
}
std::string issuer_text(uint32_t id, std::unordered_map<uint32_t, std::string>& cache) {
    if (id == UINT32_MAX) return "(no issuer)";
    if (auto it = cache.find(id); it != cache.end()) return it->second;
    DlIssuer i;
    std::string s = "?";
    if (dlist_issuer(id, i)) {
        s = i.libs ? "libs " : "game ";
        for (size_t k = 0; k < i.labels.size(); k++) s += (k ? "<" : "") + i.labels[k];
        if (i.labels.empty()) s += "-";
        std::vector<std::string> fns;
        for (uint64_t a : i.host) {
            const std::string* f = host_names.at(a);
            if (!f || plumbing(*f) || (!fns.empty() && fns.back() == *f)) continue;
            fns.push_back(*f);
            if (fns.size() == 2) break;
        }
        for (size_t k = 0; k < fns.size(); k++) s += (k ? "<" : " in ") + fns[k];
        char b[32];
        for (size_t k = 0; k < i.frames.size(); k++) std::snprintf(b, sizeof b, "%s%llx", k ? "<" : " from ", (unsigned long long)i.frames[k]), s += b;
    }
    cache.emplace(id, s);
    return s;
}

const char* const kKinds[] = {"packet", "load", "job", "layer", "gate", "compute", "head", "immediate"};
const char* const kOps[] = {"draw", "drawx", "drawind", "mesh", "disp", "dispind"};
const char* prim_name(int p) {
    static const char* const n[] = {"points", "lines", "lineloop", "linestrip", "tris", "tristrip", "trifan", "quads", "quadstrip",
                                    "polygon", "linesadj", "linestripadj", "trisadj", "tristripadj", "patches"};
    return p >= 0 && p < (int)(sizeof n / sizeof *n) ? n[p] : "prim?";
}
std::string tex_brief(const nvn_tex& t) {
    char b[96];
    std::snprintf(b, sizeof b, "x%llu %ux%u f%#x", (unsigned long long)t.serial, t.d.width, t.d.height, t.d.format);
    return b;
}
std::string lower(std::string s) {
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

// ---- the tree of the held frame, built once
struct Builder {
    DlModel& m;
    std::unordered_map<uint32_t, std::string> issuers;
    std::unordered_map<uint32_t, std::string> tex_names;
    std::unordered_map<uint64_t, std::string> progs;
    // (the state the actions show)
    uint64_t prog = 0;
    std::string rt = "rt -", vp = "vp -", sc = "sc -";
    uint32_t tex[6][32]{};
    uint64_t tex_src[6][32]{};

    int32_t node(DlNode::Kind k, int32_t parent, std::string text) {
        DlNode d;
        d.kind = k, d.parent = parent, d.depth = parent < 0 ? 0 : (uint16_t)(m.nodes[parent].depth + 1), d.text = std::move(text);
        m.nodes.push_back(std::move(d));
        return (int32_t)m.nodes.size() - 1;
    }
    const std::string& prog_brief(uint64_t s) {
        auto it = progs.find(s);
        if (it != progs.end()) return it->second;
        char b[256];
        shader_brief(s, b, sizeof b);
        return progs.emplace(s, b).first->second;
    }
    const std::string& tex_name(uint32_t id) {
        auto it = tex_names.find(id);
        if (it != tex_names.end()) return it->second;
        char b[256];
        pool_brief(id, b, sizeof b);
        return tex_names.emplace(id, b).first->second;
    }
    std::string textures() {
        std::string out;
        const std::string& pb = prog ? prog_brief(prog) : std::string();
        for (int st = 0; st < 6; st++) {
            char key[4] = {(char)('0' + st), ':', 0};
            if (prog && pb.find(key) == std::string::npos) continue;
            for (int k = 0; k < 32; k++) {
                uint32_t id = tex[st][k];
                if (tex_src[st][k]) {   // (a deferred handle: read as the game's array holds it now)
                    uint64_t v = 0;
                    const void* at = reinterpret_cast<const void*>(static_cast<uintptr_t>(tex_src[st][k]));
                    if (hos_mapped_range(at, 8)) std::memcpy(&v, at, 8);
                    id = v ? (uint32_t)v & 0xFFFFF : 0;
                }
                if (!id) continue;
                char b[32];
                std::snprintf(b, sizeof b, "\n  tex %d:%d = %u ", st, k, id);
                out += b + tex_name(id);
            }
        }
        return out;
    }
    void list(const List* l, int32_t parent) {
        char b[160];
        std::snprintf(b, sizeof b, "l%u %s lr=%llx%s", l->serial, kKinds[std::min<uint32_t>(l->info.kind, 7)], (unsigned long long)l->info.lr,
                      dlist_records(l) ? "" : " (not captured)");
        const int32_t me = node(DlNode::List, parent, b);
        if (dlist_records(l)) records(*dlist_records(l), me, 0);
    }
    void records(const std::vector<uint8_t>& buf, int32_t list_node, int depth) {
        const DlTex* slots[9]{};
        uint32_t issuer = UINT32_MAX;
        int32_t at = list_node, pass = -1;   // (where actions go: the packet open, or the list; the pass in it)
        std::vector<int32_t> open;           // (packets open)
        each_record(buf, [&](const PktHdr& h, const uint8_t* p, const uint8_t*, size_t) {
            switch (h.kind) {
            case DL_ISSUER: issuer = pkt_get<uint32_t>(p); return;
            case DL_TEX: {
                const DlTex* t = reinterpret_cast<const DlTex*>(p);
                if (t->slot < 9) slots[t->slot] = t;
                return;
            }
            case DL_PACKET: {
                const DlPacket pk = pkt_get<DlPacket>(p);
                char b[160];
                std::snprintf(b, sizeof b, "k%u %s/%u lr=%llx", pk.serial, kKinds[std::min<uint32_t>(pk.kind, 7)], pk.load_kind, (unsigned long long)pk.lr);
                open.push_back(at);
                at = node(DlNode::Packet, at, b);
                return;
            }
            case DL_END:
                if (!open.empty()) at = open.back(), open.pop_back();
                return;
            case DL_CALL: {
                const List* c = pkt_get<const List*>(p);
                if (depth < 8) {
                    char b[160];
                    std::snprintf(b, sizeof b, "l%u %s lr=%llx%s", c->serial, kKinds[std::min<uint32_t>(c->info.kind, 7)], (unsigned long long)c->info.lr,
                                  dlist_records(c) ? "" : " (not captured)");
                    const int32_t cn = node(DlNode::List, at, b);
                    if (dlist_records(c)) records(*dlist_records(c), cn, depth + 1);
                }
                std::memset(slots, 0, sizeof slots);
                return;
            }
            default: break;
            }
            switch (h.kind) {
            case CMD_SET_RENDER_TARGETS: {
                const auto r = pkt_get<PSetRT>(p);
                rt = "rt";
                for (int i = 0; i < r.n && i < 8; i++) rt += " c" + std::to_string(i) + "=" + (r.color[i] && slots[i] ? tex_brief(slots[i]->t) : std::string("-"));
                rt += " d=" + (r.depth && slots[8] ? tex_brief(slots[8]->t) : std::string("-"));
                if (open.empty()) {
                    std::string head = "pass " + rt.substr(3);
                    pass = node(DlNode::Pass, list_node, head);
                    at = pass;
                }
                break;
            }
            case CMD_SET_VIEWPORTS: {
                const auto r = pkt_get<PViewports>(p);
                if (r.n > 0 && r.first == 0) {
                    float v[4];
                    std::memcpy(v, p + sizeof r, 16);
                    char b[96];
                    std::snprintf(b, sizeof b, "vp %g,%g %gx%g", v[0], v[1], v[2], v[3]);
                    vp = b;
                }
                break;
            }
            case CMD_SET_SCISSOR: {
                const auto r = pkt_get<PScissor>(p);
                char b[96];
                std::snprintf(b, sizeof b, "sc %d,%d %dx%d", r.x, r.y, r.w, r.h);
                sc = b;
                break;
            }
            case CMD_BIND_PROGRAM: {
                const auto r = pkt_get<PBindProg>(p);
                prog = r.has_prog ? r.prog.serial : 0;
                break;
            }
            case CMD_BIND_TEXTURES: {
                const auto r = pkt_get<PBindHandles>(p);
                if (r.stage < 0 || r.stage > 5) break;
                for (int k = 0; k < std::clamp(r.n, 0, 32); k++) {
                    const int slot = r.first + k;
                    if (slot < 0 || slot >= 32) continue;
                    uint64_t v = 0;
                    std::memcpy(&v, p + sizeof r + 8 * k, 8);
                    tex[r.stage][slot] = (uint32_t)v & 0xFFFFF;
                    tex_src[r.stage][slot] = r.src ? r.src + 8ull * k : 0;
                }
                break;
            }
            default: break;
            }
            std::memset(slots, 0, sizeof slots);
            if (!is_action(h.kind)) return;
            const int64_t num = m.actions++;
            char b[200];
            const char* op = nullptr;
            switch (h.kind) {
            case CMD_DRAW_ARRAYS: { const auto r = pkt_get<PDrawArrays>(p); std::snprintf(b, sizeof b, "#%lld draw %s %d i%d", (long long)num, prim_name(r.prim), r.count, r.instances); break; }
            case CMD_DRAW_ELEMENTS: { const auto r = pkt_get<PDrawElements>(p); std::snprintf(b, sizeof b, "#%lld drawx %s %d i%d", (long long)num, prim_name(r.prim), r.count, r.instances); break; }
            case CMD_DRAW_INDIRECT: { const auto r = pkt_get<PDrawIndirect>(p); std::snprintf(b, sizeof b, "#%lld drawind %s max%d", (long long)num, prim_name(r.prim), r.max_draws); break; }
            case CMD_DRAW_MESH: std::snprintf(b, sizeof b, "#%lld mesh", (long long)num); break;
            case CMD_DISPATCH_COMPUTE: { const auto r = pkt_get<PDispatch>(p); std::snprintf(b, sizeof b, "#%lld disp %d,%d,%d", (long long)num, r.x, r.y, r.z); break; }
            default:
                op = h.kind == CMD_DISPATCH_COMPUTE_INDIRECT ? "dispind" : h.kind == CMD_CLEAR_COLOR ? "clr" : h.kind == CMD_CLEAR_DEPTH_STENCIL ? "clrds"
                   : h.kind == CMD_CLEAR_TEXTURE ? "clrt" : h.kind == CMD_CLEAR_BUFFER ? "clrb" : h.kind == CMD_COPY_BUFFER_TO_BUFFER ? "cpbb"
                   : h.kind == CMD_COPY_BUFFER_TO_TEXTURE ? "cpbt" : h.kind == CMD_COPY_TEXTURE_TO_BUFFER ? "cptb" : h.kind == CMD_COPY_TEXTURE_TO_TEXTURE ? "cptt" : "uub";
                std::snprintf(b, sizeof b, "#%lld %s", (long long)num, op);
                break;
            }
            const bool draw = is_draw(h.kind), work = draw || is_dispatch(h.kind);
            std::string row = b;
            std::string detail;
            if (work) {
                char pb[64];
                std::snprintf(pb, sizeof pb, "prog p%llu ", (unsigned long long)prog);
                detail = pb + (prog ? prog_brief(prog) : std::string("-"));
                const std::string iss = issuer_text(issuer, issuers);
                row += "  " + (prog ? prog_brief(prog) : std::string("-")) + "  " + iss;
                detail += textures();
                if (draw) detail += "\n" + rt + "\n" + vp + "  " + sc;
                detail += "\nissuer @" + (issuer == UINT32_MAX ? std::string("?") : std::to_string(issuer)) + " " + iss;
            } else {
                if (h.kind == CMD_CLEAR_COLOR || h.kind == CMD_CLEAR_DEPTH_STENCIL) detail = rt;
                row += "  " + issuer_text(issuer, issuers);
            }
            const int32_t me = node(DlNode::Action, at, row);
            DlNode& d = m.nodes[me];
            d.num = num, d.draw = draw, d.detail = std::move(detail);
            d.draws = draw, d.dispatches = is_dispatch(h.kind), d.first = d.last = num;
            m.action_node.push_back(me);
            m.draws += draw;
            for (int32_t up = d.parent; up >= 0; up = m.nodes[up].parent) {
                DlNode& u = m.nodes[up];
                u.draws += draw, u.dispatches += is_dispatch(h.kind);
                if (u.first < 0) u.first = num;
                u.last = num;
            }
        });
    }
    void build(const DlFrame& f) {
        m.present = f.present;
        host_names.load();
        for (size_t i = 0; i < f.subs.size(); i++) {
            char b[64];
            std::snprintf(b, sizeof b, "s%zu q%llx", i, (unsigned long long)f.subs[i].first);
            const int32_t s = node(DlNode::Sub, -1, b);
            for (const List* l : f.subs[i].second) list(l, s);
        }
        // (each node's end, its counts in its row)
        for (int32_t i = (int32_t)m.nodes.size() - 1; i >= 0; i--) {
            DlNode& d = m.nodes[i];
            if (d.end == 0) d.end = i + 1;
            if (d.parent >= 0) m.nodes[d.parent].end = std::max(m.nodes[d.parent].end, d.end);
        }
        for (DlNode& d : m.nodes) {
            if (d.kind != DlNode::Action) {
                char b[96];
                if (d.first >= 0) std::snprintf(b, sizeof b, "  draws=%u disp=%u #%lld-#%lld", d.draws, d.dispatches, (long long)d.first, (long long)d.last);
                else std::snprintf(b, sizeof b, "  (no commands)");
                d.text += b;
            }
            d.search = lower(d.text + "\n" + d.detail);
        }
        char b[160];
        std::snprintf(b, sizeof b, "frame %llu: %zu submissions, %lld commands, %lld draws", (unsigned long long)f.present, f.subs.size(),
                      (long long)m.actions, (long long)m.draws);
        m.summary = b;
    }
};

/// A command by its number, or ?<text>[+k|-k]: the first draw whose row or state holds the text (as the overlay's
/// filter matches; a frame's numbers differ from run to run), k commands on or back
int64_t pick_draw(const char* v, const DlModel& m) {
    if (!v || !*v) return -1;
    if (*v != '?') return std::strtoll(*v == '#' ? v + 1 : v, nullptr, 0);
    std::string q = lower(v + 1);
    int64_t on = 0;
    if (const size_t s = q.find_last_of("+-"); s != std::string::npos && s + 1 < q.size() && q.find_first_not_of("0123456789", s + 1) == std::string::npos)
        on = std::strtoll(q.c_str() + s, nullptr, 10), q.resize(s);
    for (const DlNode& d : m.nodes)
        if (d.kind == DlNode::Action && d.draw && d.search.find(q) != std::string::npos) return std::clamp<int64_t>(d.num + on, 0, (int64_t)m.actions - 1);
    logf("dlist view: no draw holds '%s'", q.c_str());
    return -1;
}

/// debug.dlist_mute's list: #n, a-b, l<serial> (each call of that list), s<i> (a submission), ?<text> (every draw and
/// dispatch whose row or state holds it), <pick>..<pick> (pick_draw's: a range), ^<pick> (the list that command is in)
std::vector<std::pair<int64_t, int64_t>> parse_mute(const char* v, const DlModel& m) {
    std::vector<std::pair<int64_t, int64_t>> out;
    if (!v) return out;
    std::string s = v;
    size_t at = 0;
    while (at <= s.size()) {
        size_t end = s.find(',', at);
        if (end == std::string::npos) end = s.size();
        std::string w = s.substr(at, end - at);
        at = end + 1;
        if (w.empty()) continue;
        if (w[0] == '#') w = w.substr(1);
        if (const size_t dots = w.find(".."); dots != std::string::npos) {   // (a range between two picks: ?a..?b+3)
            const int64_t a = pick_draw(w.substr(0, dots).c_str(), m), b = pick_draw(w.substr(dots + 2).c_str(), m);
            if (a >= 0 && b >= a) out.emplace_back(a, b);
            continue;
        }
        if (w[0] == '^') {   // (the list a pick is in: its subtree)
            const int64_t a = pick_draw(w.c_str() + 1, m);
            if (a < 0 || a >= (int64_t)m.action_node.size()) continue;
            int32_t k = m.action_node[a];
            while (k >= 0 && m.nodes[k].kind != DlNode::List) k = m.nodes[k].parent;
            if (k >= 0 && m.nodes[k].first >= 0) out.emplace_back(m.nodes[k].first, m.nodes[k].last);
            continue;
        }
        if (w[0] == '?') {
            const std::string q = lower(w.substr(1));
            for (const DlNode& d : m.nodes)
                if (d.kind == DlNode::Action && (d.draws || d.dispatches) && d.search.find(q) != std::string::npos) out.emplace_back(d.num, d.num);
            continue;
        }
        if (w[0] == 'l' || w[0] == 's') {
            const std::string want = (w[0] == 'l' ? "l" : "s") + w.substr(1) + " ";
            for (const DlNode& d : m.nodes)
                if ((d.kind == (w[0] == 'l' ? DlNode::List : DlNode::Sub)) && !d.text.compare(0, want.size(), want) && d.first >= 0) out.emplace_back(d.first, d.last);
            continue;
        }
        char* e = nullptr;
        const long long a = std::strtoll(w.c_str(), &e, 0);
        long long b = a;
        if (e && *e == '-') b = std::strtoll(e + 1, nullptr, 0);
        out.emplace_back(a, b);
    }
    return out;
}

}  // namespace

void dlview_init() {
    const char* v = dbg_value(SET_DBG_DLIST_VIEW);
    if (!v || !*v) return;
    char* end = nullptr;
    target = std::strtoll(v, &end, 0);
    if (end && *end == '+') apply_after = std::max<int64_t>(0, std::strtoll(end + 1, &end, 0));
    if (end && *end == 'x') close_after = std::max<int64_t>(0, std::strtoll(end + 1, nullptr, 0));
    dlist_capture(target);
    state.store(Capturing);
    dlview_armed.store(true);
    logf("dlist view: frame %lld is held and drawn again each present from the present after it (debug.dlist_view)", (long long)target);
}

void dlview_frame(const DlFrame& f) {
    if (state.load() != Capturing || (int64_t)f.present != target) return;
    held = f;
    for (auto& [q, ls] : held.subs)
        for (List* l : ls) list_ref(l);
    state.store(Held);
}

void dlview_present(uint64_t n, const nvn_tex* t, const int crop[4]) {
    static thread_local bool inside = false;   // (the viewer's own presents)
    if (inside) return;
    const int s = state.load();
    if (s == Capturing && close_asked.exchange(false)) {
        dlist_capture(-1), state.store(Idle), dlview_armed.store(false);
        return;
    }
    if (s == Idle) {   // (opened: the next whole frame)
        target = (int64_t)n + 3;
        dlist_capture(target);
        state.store(Capturing);
        logf("dlist view: opened at present %llu, frame %lld is held", (unsigned long long)n, (long long)target);
        return;
    }
    if (s == Capturing && (int64_t)n > target + 1) {   // (no submission in the frame: another)
        target = (int64_t)n + 3;
        dlist_capture(target);
        return;
    }
    if (s != Held || !t || held.subs.empty()) return;
    inside = true;
    const nvn_tex tex = *t;
    int c[4]{};
    if (crop) std::memcpy(c, crop, sizeof c);
    const uint64_t queue = held.subs.back().first;
    {
        auto mm = std::make_shared<DlModel>();
        Builder{*mm}.build(held);
        std::lock_guard lk(mu);
        ctl = scripted = DlCtl{};
        scripted.step = pick_draw(dbg_value(SET_DBG_DLIST_STEP), *mm);
        scripted.hl = pick_draw(dbg_value(SET_DBG_DLIST_HL), *mm);
        scripted.mute = parse_mute(dbg_value(SET_DBG_DLIST_MUTE), *mm);
        if (!apply_after) ctl = scripted;
        model = mm;
        // (the uniform blocks the game wrote again since the submissions: the replay reads them as they are now)
        size_t changed = 0, all = 0;
        for (size_t i = 0; i < held.subs.size(); i++) {
            std::vector<uint32_t> now;
            dlist_ubo_hashes(held.subs[i].second, now);
            const std::vector<uint32_t>& was = held.ubo_hashes[i];
            for (size_t k = 0; k < std::min(now.size(), was.size()); k++) changed += now[k] != was[k];
            all += now.size();
        }
        logf("dlist view: %s held at present %llu (%zu of %zu uniform blocks written again since; step %lld, highlight %lld, %zu mutes)",
             mm->summary.c_str(), (unsigned long long)n, changed, all, (long long)scripted.step, (long long)scripted.hl, scripted.mute.size());
        if (apply_after) logf("dlist view: the step, highlight and mutes apply from the %lld-th present held on", (long long)apply_after);
    }
    rx_nvn_finish();   // (the frame ran: what it wrote is what each replay starts from)
    keep_writes(held);
    state.store(Frozen);
    uint64_t fence = 0;
    int64_t frames = 0, last_skipped = -1;
    auto next = clk::now();
    while (!close_asked.load()) {
        if (fence) rx_nvn_wait(fence, 2000000000ull);
        const auto now = clk::now();
        if (next > now) std::this_thread::sleep_for(next - now);
        next = std::max(next, now) + std::chrono::microseconds(16667);
        DlCtl cc;
        {
            std::lock_guard lk(mu);
            if (apply_after && frames == apply_after) ctl = scripted;
            cc = ctl;
        }
        for (const Kept& k : kept) nvn_gpu_write(k.addr, k.bytes.data(), k.bytes.size());
        int64_t skipped = 0;
        std::string runs;
        const nvn_tex* shown = replay(held, queue, cc, skipped, runs);
        if (skipped != last_skipped || frames == 0)
            logf("dlist view: present %llu: step %lld, highlight %lld, %zu mutes: %lld commands not run%s%s", (unsigned long long)present_count() + 1,
                 (long long)cc.step, (long long)cc.hl, cc.mute.size(), (long long)skipped, skipped ? ":" : "", runs.c_str()), last_skipped = skipped;
        fence = rx_nvn_fence_q(queue);
        gpu_present_queue(queue);
        static const int whole[4] = {0, 0, 0, 0};
        present(shown ? shown : &tex, shown ? whole : c);
        frames++;
        if (close_after && frames >= close_after) close_asked.store(true);
    }
    close_asked.store(false);
    if (fence) rx_nvn_wait(fence, 2000000000ull);
    for (auto& [q, ls] : held.subs)
        for (List* l : ls) list_unref(l);
    held = DlFrame{};
    kept.clear();
    {
        std::lock_guard lk(mu);
        model.reset();
    }
    state.store(Idle);
    dlview_armed.store(false);
    logf("dlist view: closed after %lld presents; the game goes on", (long long)frames);
    inside = false;
}

bool dlview_frozen() { return state.load() == Frozen; }
std::shared_ptr<const DlModel> dlview_model() {
    std::lock_guard lk(mu);
    return model;
}
DlCtl dlview_ctl() {
    std::lock_guard lk(mu);
    return ctl;
}
void dlview_set(const DlCtl& c) {
    std::lock_guard lk(mu);
    ctl = c;
}
bool dlview_open() { return state.load() != Idle; }
bool dlview_toggle() {
    if (state.load() == Idle) {
        close_asked.store(false);
        dlview_armed.store(true);
        return true;
    }
    close_asked.store(true);
    return false;
}

}  // namespace hsd
