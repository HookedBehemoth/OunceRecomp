// The display-list viewer (vk_dlview.h, docs/dlist.md): its frame held, recorded again each present with the step, the
// mutes and the highlight; the frame's tree and the textures it writes and reads for the overlay; the view's copy of an
// image before the diff's command, and the pixel history, each from replays cut short.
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
#include "vk_compute.h"
#include "vk_draw.h"
#include "vk_image.h"
#include "vk_internal.h"
#include "vk_lists.h"
#include "vk_overlay.h"
#include "vk_packet.h"
#include "vk_pool.h"
#include "vk_shader.h"
#include "gpu_cmd_api.h"
#include "vk_list_api.h"
#include "vk_address_map.h"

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
    case CMD_COPY_BUFFER_TO_TEXTURE: case CMD_COPY_TEXTURE_TO_BUFFER: case CMD_COPY_TEXTURE_TO_TEXTURE:
    case CMD_UPDATE_UNIFORM_BUFFER: return true;
    default: return false;
    }
}
bool is_draw(uint32_t k) { return k == CMD_DRAW_ARRAYS || k == CMD_DRAW_ELEMENTS || k == CMD_DRAW_INDIRECT || k == CMD_DRAW_MESH; }
constexpr int kDepth = 8;    // (calls nested deeper are run as they were, not walked: not in the tree, not stepped)
bool is_dispatch(uint32_t k) { return k == CMD_DISPATCH_COMPUTE || k == CMD_DISPATCH_COMPUTE_INDIRECT; }

// ---- the replay: each captured list recorded again into a new list, the step, mutes and highlight applied
struct Replay {
    const DlCtl& c;
    int64_t cut = INT64_MAX;    // (the first event not run: an action, or a call of a list not captured)
    int64_t n = 0;              // (the next action's #n)
    int64_t ev = 0;             // (the next event's number: DlNode::ev)
    const vk::Texture* rt = nullptr;      // (the first colour target now, as at the capture)
    const vk::Texture* shown = nullptr;   // (the step's colour target: what the screen shows)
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
        auto obj = [&](int s, const vk::Texture* t) -> const vk::Texture* { return t && slots[s] ? &slots[s]->t : t; };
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
                if (!(depth < kDepth && dlist_records(callee)) && ev++ >= cut) {   // (a list not captured, past the cut: not called)
                    std::memset(slots, 0, sizeof slots);
                    return;
                }
                if (depth < kDepth && dlist_records(callee)) {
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
                if (ev++ >= cut) skip = true;
                if (c.step >= 0 && k == c.step) shown = rt;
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
            } else if (h.kind == CMD_CLEAR_BUFFER) {
                const auto b = pkt_get<PClearBuf>(p);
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
        if (!vk::ReadMemory(a, k.bytes.data(), n)) {
            skipped += n;
            continue;
        }
        bytes += n;
        kept.push_back(std::move(k));
    }
    logf("dlist view: %zu ranges the frame may write kept (%.1f MB), put back before each present; %.1f MB not kept (only the GPU's copy, or memory the GPU only reads)",
         kept.size(), bytes / 1048576.0, skipped / 1048576.0);
}

/// The frame recorded again and submitted on one queue (the present's), in its order, no event from cut on run (an
/// action, or a list not captured: DlNode::ev); the actions not run (their count, as ranges) and the step's colour target
const vk::Texture* replay(const DlFrame& f, gpu_queue* queue, const DlCtl& c, int64_t cut, int64_t& skipped, std::string& runs) {
    Replay r{c, cut};
    for (const auto& [q, lists] : f.subs) {
        std::vector<void*> out;
        std::vector<List*> made;
        for (List* l : lists) {
            if (!dlist_records(l)) {
                if (r.ev++ < cut) out.push_back(l);
                continue;
            }
            List* d = (List*)gpu_list_begin(&l->info);
            r.records(d, l, 0);
            gpu_list_end(d);
            out.push_back(d), made.push_back(d);
        }
        gpu_queue_submit(queue, out.data(), (uint32_t)out.size());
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
    static const char* const P[] = {"hsd::", "vk::", "gpu_", "hr_nvn", "nvn", "Nvn", "call_", "dlist", "renderer_", "rx_", "backtrace", "hos_",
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
        s = "libs ";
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
std::string tex_brief(const vk::Texture& t) {
    char b[96];
    std::snprintf(b, sizeof b, "x%llu %ux%u f%#x", (unsigned long long)t.GetSerial(), t.GetShape().width, t.GetShape().height, (int)t.GetFormat());
    return b;
}
std::string lower(std::string s) {
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

// ---- the tree of the held frame, built once
/// An issuer's first label (or its first host function): a target's name says who first writes it
std::string issuer_short(const std::string& iss) {
    std::string s = iss.compare(0, 5, "libs ") && iss.compare(0, 5, "game ") ? iss : iss.substr(5);
    if (!s.compare(0, 1, "-")) {
        const size_t in = s.find(" in ");
        s = in == std::string::npos ? std::string() : s.substr(in + 4);
    }
    const size_t cut = s.find_first_of("< ");
    return cut == std::string::npos ? s : s.substr(0, cut);
}

struct Builder {
    DlModel& m;
    std::unordered_map<uint32_t, std::string> issuers;
    std::unordered_map<uint32_t, std::string> tex_names;
    std::unordered_map<uint64_t, std::string> progs;
    std::unordered_map<uint64_t, std::vector<DlStageUse>> uses;   // (by program serial: its stages' interfaces)
    std::map<std::tuple<const Image*, uint32_t, uint32_t>, int32_t> image_index;
    std::vector<std::string> first_by, briefs;   // (by image: who first writes it; a pool name with an asset's)
    // (the state the actions show)
    const vk::Program* prog = nullptr;
    std::string rt = "rt -", vp = "vp -", sc = "sc -";
    uint32_t tex[6][32]{};
    uint64_t tex_src[6][32]{};
    uint32_t img[6][32]{};       // (image handles: the images a stage may store to)
    uint64_t img_src[6][32]{};
    int32_t color[8] = {-1, -1, -1, -1, -1, -1, -1, -1}, depth_rt = -1;   // (the targets set, as images)
    uint32_t chmask = 0xFFFFFFFFu;   // (the channel mask state: 4 bits a target)
    bool ds_write = true;            // (the depth-stencil state writes depth or may write stencil)

    int32_t node(DlNode::Kind k, int32_t parent, std::string text) {
        DlNode d;
        d.kind = k, d.parent = parent, d.depth = parent < 0 ? 0 : (uint16_t)(m.nodes[parent].depth + 1), d.text = std::move(text);
        m.nodes.push_back(std::move(d));
        return (int32_t)m.nodes.size() - 1;
    }
    const std::string& prog_brief(const vk::Program& p) {
        auto it = progs.find(p.serial);
        if (it != progs.end()) return it->second;
        char b[256];
        shader_brief(p, b, sizeof b);
        return progs.emplace(p.serial, b).first->second;
    }
    const std::string& tex_name(uint32_t id) {
        auto it = tex_names.find(id);
        if (it != tex_names.end()) return it->second;
        char b[256];
        pool_brief(id, b, sizeof b);
        return tex_names.emplace(id, b).first->second;
    }
    /// The bound program's stages' interfaces (none while not translated); a dispatch's is its compute stage
    const std::vector<DlStageUse>& prog_uses(bool compute) {
        const uint64_t serial = prog ? prog->serial : 0;
        auto it = uses.find(serial);
        if (it != uses.end()) return it->second;
        std::vector<DlStageUse> u;
        if (compute) {
            DlStageUse one;
            uint64_t key = 0;
            if (prog && compute_uses(*prog, one, key)) u.push_back(one);
        } else if (prog) {
            shader_uses(*prog, u);
        }
        return uses.emplace(serial, std::move(u)).first->second;
    }
    // ---- the images: one entry per texture's level and layer, held while the frame is
    int32_t image_of(Image* im, uint32_t level, uint32_t layer) {
        if (!im || im->placeholder) return -1;
        level = std::min(level, im->levels - 1), layer = std::min(layer, im->layers - 1);
        const auto key = std::make_tuple((const Image*)im, level, layer);
        if (auto it = image_index.find(key); it != image_index.end()) return it->second;
        DlImage d;
        d.im = im, d.level = level, d.layer = layer;
        d.w = std::max(1u, im->width >> level), d.h = std::max(1u, im->height >> level);
        d.format = (uint32_t)im->format;
        d.depth = (im->aspect & VK_IMAGE_ASPECT_DEPTH_BIT) != 0, d.stencil = (im->aspect & VK_IMAGE_ASPECT_STENCIL_BIT) != 0;
        d.shown = im->samples == VK_SAMPLE_COUNT_1_BIT && im->type == VK_IMAGE_TYPE_2D;
        image_hold(im);
        m.images.push_back(std::move(d));
        first_by.emplace_back(), briefs.emplace_back();
        return image_index[key] = (int32_t)m.images.size() - 1;
    }
    int32_t image_of(const DlTex* t, const vk::TextureView* v) {
        if (!t) return -1;
        return image_of(image_find(&t->t), v ? v->GetFirstLevel() : 0, v ? v->GetFirstLayer() : 0);
    }
    int32_t image_of_id(uint32_t id) {
        if (!id) return -1;
        const int32_t i = image_of(const_cast<Image*>(pool_image(id)), 0, 0);
        if (i >= 0 && briefs[i].empty()) briefs[i] = tex_name(id);
        return i;
    }
    /// A handle bound for a stage's slot, as the game's array holds it now when it was bound from one (deferred)
    static uint32_t handle(uint32_t id, uint64_t src) {
        if (!src) return id;
        uint64_t v = 0;
        const void* at = reinterpret_cast<const void*>(static_cast<uintptr_t>(src));
        if (hos_mapped_range(at, 8)) std::memcpy(&v, at, 8);
        return v ? (uint32_t)v & 0xFFFFF : 0;
    }
    /// The textures the bound program's stages read (the slots a stage reads, when its interface is known): the
    /// detail's lines, and the reads
    std::string textures(bool compute, std::vector<DlRead>& reads) {
        std::string out;
        const std::string& pb = prog ? prog_brief(*prog) : std::string();
        const std::vector<DlStageUse>& u = prog_uses(compute);
        for (int st = 0; st < 6; st++) {
            char key[4] = {(char)('0' + st), ':', 0};
            if (prog && pb.find(key) == std::string::npos) continue;
            const DlStageUse* su = nullptr;
            for (const DlStageUse& x : u)
                if (x.stage == st && (x.flags & DLU_KNOWN)) su = &x;
            for (int k = 0; k < 32; k++) {
                const uint32_t id = handle(tex[st][k], tex_src[st][k]);
                if (!id) continue;
                char b[32];
                std::snprintf(b, sizeof b, "\n  tex %d:%d = %u ", st, k, id);
                out += b + tex_name(id);
                if (su && !(su->flags & DLU_TEX_ANY) && !(su->tex[k / 32] >> (k % 32) & 1)) continue;   // (bound, not read)
                std::snprintf(b, sizeof b, "%d:%d", st, k);
                if (const int32_t i = image_of_id(id); i >= 0) reads.push_back({b, i});
            }
        }
        return out;
    }
    /// The images the bound program's stages store to (written image slots; any bound one when a handle comes from a
    /// bank word no slot has)
    void stored(bool compute, std::vector<int32_t>& w) {
        for (const DlStageUse& u : prog_uses(compute)) {
            if (u.stage < 0 || u.stage > 5 || !(u.flags & DLU_KNOWN)) continue;
            for (int k = 0; k < 32; k++)
                if ((u.flags & DLU_IMG_ANY) || (u.img_written >> k & 1))
                    if (const int32_t i = image_of_id(handle(img[u.stage][k], img_src[u.stage][k])); i >= 0) w.push_back(i);
        }
    }
    void list(const List* l, int32_t parent) {
        char b[160];
        std::snprintf(b, sizeof b, "l%u %s%s", l->serial, kKinds[std::min<uint32_t>(l->info.kind, 7)],
                      dlist_records(l) ? "" : " (not captured)");
        const int32_t me = node(DlNode::List, parent, b);
        if (dlist_records(l)) records(*dlist_records(l), me, 0);
        else event(me);
    }
    /// The next event (an action, or a call of a list not captured: what a replay cuts at) at node i
    void event(int32_t i) {
        if (i >= 0) m.nodes[i].ev = (int64_t)m.event_node.size();
        m.event_node.push_back(i);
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
                std::snprintf(b, sizeof b, "k%u %s/%u", pk.serial, kKinds[std::min<uint32_t>(pk.kind, 7)], pk.load_kind);
                open.push_back(at);
                at = node(DlNode::Packet, at, b);
                return;
            }
            case DL_END:
                if (!open.empty()) at = open.back(), open.pop_back();
                return;
            case DL_CALL: {
                const List* c = pkt_get<const List*>(p);
                int32_t cn = -1;
                if (depth < kDepth) {
                    char b[160];
                    std::snprintf(b, sizeof b, "l%u %s%s", c->serial, kKinds[std::min<uint32_t>(c->info.kind, 7)],
                                  dlist_records(c) ? "" : " (not captured)");
                    cn = node(DlNode::List, at, b);
                    if (dlist_records(c)) records(*dlist_records(c), cn, depth + 1);
                }
                if (!(depth < kDepth && dlist_records(c))) event(cn);
                std::memset(slots, 0, sizeof slots);
                return;
            }
            default: break;
            }
            std::vector<int32_t> writes;   // (an action's)
            std::vector<DlRead> reads;
            auto write = [&](int32_t i) {
                if (i >= 0 && std::find(writes.begin(), writes.end(), i) == writes.end()) writes.push_back(i);
            };
            switch (h.kind) {
            case CMD_SET_RENDER_TARGETS: {
                const auto r = pkt_get<PSetRT>(p);
                rt = "rt";
                for (int i = 0; i < r.n && i < 8; i++) rt += " c" + std::to_string(i) + "=" + (r.color[i] && slots[i] ? tex_brief(slots[i]->t) : std::string("-"));
                rt += " d=" + (r.depth && slots[8] ? tex_brief(slots[8]->t) : std::string("-"));
                for (int i = 0; i < 8; i++) color[i] = i < r.n && r.color[i] ? image_of(slots[i], r.has_cview[i] ? &r.cview[i] : nullptr) : -1;
                depth_rt = r.depth ? image_of(slots[8], r.has_dview ? &r.dview : nullptr) : -1;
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
                prog = r.prog;
                break;
            }
            case CMD_BIND_CHANNEL_MASK_STATE: chmask = pkt_get<nn::gfx::ChannelMaskState>(p).channels; break;
            case CMD_BIND_DEPTH_STENCIL_STATE: {
                const auto r = pkt_get<nn::gfx::DepthStencilTestState>(p);
                ds_write = r.depthWrite || r.stencilTest;
                break;
            }
            case CMD_BIND_TEXTURES:
            case CMD_BIND_IMAGES: {
                const auto r = pkt_get<PBindHandles>(p);
                if (r.stage < 0 || r.stage > 5) break;
                uint32_t(&ids)[32] = h.kind == CMD_BIND_TEXTURES ? tex[r.stage] : img[r.stage];
                uint64_t(&src)[32] = h.kind == CMD_BIND_TEXTURES ? tex_src[r.stage] : img_src[r.stage];
                for (int k = 0; k < std::clamp(r.n, 0, 32); k++) {
                    const int slot = r.first + k;
                    if (slot < 0 || slot >= 32) continue;
                    uint64_t v = 0;
                    std::memcpy(&v, p + sizeof r + 8 * k, 8);
                    ids[slot] = (uint32_t)v & 0xFFFFF;
                    src[slot] = r.src ? r.src + 8ull * k : 0;
                }
                break;
            }
            // (what a clear or a copy writes and reads: its texture objects are the slots' copies)
            case CMD_CLEAR_COLOR: {
                const auto r = pkt_get<PClearColor>(p);
                if (r.index >= 0 && r.index < 8 && r.mask) write(color[r.index]);
                break;
            }
            case CMD_CLEAR_DEPTH_STENCIL: write(depth_rt); break;
            case CMD_CLEAR_TEXTURE: {
                const auto r = pkt_get<PClearTex>(p);
                write(image_of(slots[0], r.has_view ? &r.view : nullptr));
                break;
            }
            case CMD_COPY_BUFFER_TO_TEXTURE: {
                const auto r = pkt_get<PCopyBT>(p);
                write(image_of(slots[0], r.has_view ? &r.view : nullptr));
                break;
            }
            case CMD_COPY_TEXTURE_TO_BUFFER: {
                const auto r = pkt_get<PCopyBT>(p);
                if (const int32_t i = image_of(slots[0], r.has_view ? &r.view : nullptr); i >= 0) reads.push_back({"src", i});
                break;
            }
            case CMD_COPY_TEXTURE_TO_TEXTURE: {
                const auto r = pkt_get<PCopyTT>(p);
                write(image_of(slots[1], r.has_dv ? &r.dv : nullptr));
                if (const int32_t i = image_of(slots[0], r.has_sv ? &r.sv : nullptr); i >= 0) reads.push_back({"src", i});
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
                   : h.kind == CMD_CLEAR_TEXTURE ? "clrt" : h.kind == CMD_CLEAR_BUFFER ? "clrb" : h.kind == CMD_COPY_BUFFER_TO_TEXTURE ? "cpbt" : h.kind == CMD_COPY_TEXTURE_TO_BUFFER ? "cptb" : h.kind == CMD_COPY_TEXTURE_TO_TEXTURE ? "cptt" : "uub";
                std::snprintf(b, sizeof b, "#%lld %s", (long long)num, op);
                break;
            }
            const bool draw = is_draw(h.kind), work = draw || is_dispatch(h.kind);
            std::string row = b;
            std::string detail;
            const std::string iss = issuer_text(issuer, issuers);
            if (work) {
                char pb[64];
                std::snprintf(pb, sizeof pb, "prog p%llu ", (unsigned long long)(prog ? prog->serial : 0));
                detail = pb + (prog ? prog_brief(*prog) : std::string("-"));
                row += "  " + (prog ? prog_brief(*prog) : std::string("-")) + "  " + iss;
                detail += textures(!draw, reads);
                if (draw) {
                    detail += "\n" + rt + "\n" + vp + "  " + sc;
                    for (int i = 0; i < 8; i++)
                        if (chmask >> (4 * i) & 15) write(color[i]);
                    if (ds_write) write(depth_rt);
                }
                stored(!draw, writes);
                detail += "\nissuer @" + (issuer == UINT32_MAX ? std::string("?") : std::to_string(issuer)) + " " + iss;
            } else {
                if (h.kind == CMD_CLEAR_COLOR || h.kind == CMD_CLEAR_DEPTH_STENCIL) detail = rt;
                row += "  " + iss;
            }
            const int32_t me = node(DlNode::Action, at, row);
            event(me);
            DlNode& d = m.nodes[me];
            d.num = num, d.draw = draw, d.detail = std::move(detail);
            d.draws = draw, d.dispatches = is_dispatch(h.kind), d.first = d.last = num;
            d.reads = std::move(reads);
            for (const int32_t i : writes) {
                DlImage& im = m.images[i];
                if (im.writers.empty()) first_by[i] = issuer_short(iss);
                im.written = true;
                im.writers.push_back(num);
            }
            d.writes = std::move(writes);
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
    /// Each image's name: a target's t<k> (by its first write), size and format, level and layer, aspect, who first writes
    /// it and its asset name when a pool entry has one; a texture only read, its pool name
    void names() {
        for (int32_t i = 0; i < (int32_t)m.images.size(); i++)
            if (m.images[i].written) m.targets.push_back(i);
        std::stable_sort(m.targets.begin(), m.targets.end(), [&](int32_t a, int32_t b) { return m.images[a].writers[0] < m.images[b].writers[0]; });
        for (size_t k = 0; k < m.targets.size(); k++) {
            DlImage& d = m.images[m.targets[k]];
            char b[160];
            int n = std::snprintf(b, sizeof b, "t%zu %ux%u %s", k, d.w, d.h, format_name((VkFormat)d.format));
            if (d.level || d.layer) n += std::snprintf(b + n, sizeof b - n, " L%u/%u", d.level, d.layer);
            std::snprintf(b + n, sizeof b - n, "%s, first #%lld", d.depth ? (d.stencil ? " depth-stencil" : " depth") : "", (long long)d.writers[0]);
            d.name = b;
            const std::string& by = first_by[m.targets[k]];
            if (!by.empty()) d.name += " " + by;
            const std::string& br = briefs[m.targets[k]];
            if (const size_t q = br.find('\''); q != std::string::npos) d.name += " " + br.substr(q);
        }
        for (size_t i = 0; i < m.images.size(); i++) {
            DlImage& d = m.images[i];
            if (!d.written) d.name = "tex " + (briefs[i].empty() ? std::to_string(d.w) + "x" + std::to_string(d.h) + " " + format_name((VkFormat)d.format) : briefs[i]);
            d.search = lower(d.name);
        }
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
        names();
        for (DlNode& d : m.nodes) {
            if (d.kind != DlNode::Action) {
                char b[96];
                if (d.first >= 0) std::snprintf(b, sizeof b, "  draws=%u disp=%u #%lld-#%lld", d.draws, d.dispatches, (long long)d.first, (long long)d.last);
                else std::snprintf(b, sizeof b, "  (no commands)");
                d.text += b;
            }
            std::string w;   // (an action's written targets by name, for the filter: "t3 1920x1080 ...")
            for (const int32_t i : d.writes) w += "\nwrites " + m.images[i].name;
            d.search = lower(d.text + "\n" + d.detail + w);
        }
        char b[200];
        std::snprintf(b, sizeof b, "frame %llu: %zu submissions, %lld commands, %lld draws, %zu targets", (unsigned long long)f.present, f.subs.size(),
                      (long long)m.actions, (long long)m.draws, m.targets.size());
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

/// debug.dlist_target: t<k> or k (the k-th target), @<pick>[:k] (the k-th image that command writes, colour targets
/// first), or text (the first target whose name holds it, lower case: a format, a size, "depth", who writes it)
int32_t parse_target(const char* v, const DlModel& m) {
    if (!v || !*v) return -1;
    std::string s = v;
    if (s[0] == '@') {
        size_t colon = s.rfind(':');
        int k = 0;
        if (colon != std::string::npos && colon > 1 && s.find_first_not_of("0123456789", colon + 1) == std::string::npos && colon + 1 < s.size())
            k = std::atoi(s.c_str() + colon + 1);
        else colon = s.size();
        const int64_t a = pick_draw(s.substr(1, colon - 1).c_str(), m);
        if (a < 0 || a >= (int64_t)m.action_node.size()) return -1;
        const DlNode& d = m.nodes[m.action_node[a]];
        if (k < 0 || k >= (int)d.writes.size()) return logf("dlist view: #%lld writes no image %d", (long long)a, k), -1;
        return d.writes[k];
    }
    const size_t digits = s[0] == 't' ? 1 : 0;
    if (s.size() > digits && s.find_first_not_of("0123456789", digits) == std::string::npos) {
        const size_t k = std::strtoul(s.c_str() + digits, nullptr, 10);
        if (k < m.targets.size()) return m.targets[k];
        return logf("dlist view: the frame writes %zu targets: no t%zu", m.targets.size(), k), -1;
    }
    const std::string q = lower(s);
    for (const int32_t i : m.targets)
        if (m.images[i].search.find(q) != std::string::npos) return i;
    logf("dlist view: no target's name holds '%s'", q.c_str());
    return -1;
}

// ---- the viewer's own GPU work between replays: a copy of an image as a cut replay left it, read by the view (the diff's
// before image, the view's image without the highlight) or by the CPU (a pixel, for the pixel history). Its command buffer is sent after the replay's work and
// waited for
struct Gpu {
    VkCommandPool pool = VK_NULL_HANDLE;
    VkCommandBuffer cb = VK_NULL_HANDLE;
    VkBuffer buf = VK_NULL_HANDLE;   // (a pixel read back: depth or colour at 0, stencil at 16)
    Mem* mem = nullptr;
    uint8_t* map = nullptr;
    bool failed = false;
    VkCommandBuffer begin() {
        if (!pool && !failed) {
            failed = true;
            VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
            pi.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
            pi.queueFamilyIndex = dev.queue_family;
            VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
            ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, ai.commandBufferCount = 1;
            void* mp = nullptr;
            if (vkCreateCommandPool(dev.device, &pi, nullptr, &pool) != VK_SUCCESS) return logf("dlist view: no command pool for the view's copies"), VK_NULL_HANDLE;
            ai.commandPool = pool;
            if (vkAllocateCommandBuffers(dev.device, &ai, &cb) != VK_SUCCESS || !mem_buffer(64, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true, buf, mem, &mp) || !mp)
                return logf("dlist view: no command buffer or readback buffer for the view's copies"), VK_NULL_HANDLE;
            map = (uint8_t*)mp;
            failed = false;
        }
        if (failed) return VK_NULL_HANDLE;
        vkResetCommandBuffer(cb, 0);
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        vkBeginCommandBuffer(cb, &bi);
        barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT);
        return cb;
    }
    void barrier(VkPipelineStageFlags2 ss, VkAccessFlags2 sa, VkPipelineStageFlags2 ds, VkAccessFlags2 da) {
        VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
        mb.srcStageMask = ss, mb.srcAccessMask = sa, mb.dstStageMask = ds, mb.dstAccessMask = da;
        VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        d.memoryBarrierCount = 1;
        d.pMemoryBarriers = &mb;
        vkCmdPipelineBarrier2(cb, &d);
    }
    bool send() {
        barrier(VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT | VK_PIPELINE_STAGE_2_HOST_BIT,
                VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_HOST_READ_BIT);
        vkEndCommandBuffer(cb);
        const uint64_t v = sync_send(0, &cb, 1);
        if (!sync_wait_value(v, 2000000000ull)) return failed = true, logf("dlist view: the view's copy did not complete in 2 s: no more copies"), false;
        mem_invalidate(mem);
        return true;
    }
    void release() {
        if (buf) mem_buffer_free(buf, mem), buf = VK_NULL_HANDLE, mem = nullptr, map = nullptr;
        if (pool) vkDestroyCommandPool(dev.device, pool, nullptr), pool = VK_NULL_HANDLE, cb = VK_NULL_HANDLE;
        failed = false;
    }
} gpu;

/// The images the copies the view reads go into (kept by format and size until the viewer closes: a present may still read one)
struct BeforeImage {
    VkImage image = VK_NULL_HANDLE;
    Mem* mem = nullptr;
    VkFormat format = VK_FORMAT_UNDEFINED;
    VkImageAspectFlags aspect = 0;
    uint32_t w = 0, h = 0;
    VkComponentMapping map{};   // (the image's own: a prepared asset's channels)
    VkImageView view = VK_NULL_HANDLE, sview = VK_NULL_HANDLE;
};
std::vector<BeforeImage> befores;
DlReport report;   // (mu)

VkImageView make_view(VkImage image, VkFormat format, VkImageAspectFlags aspect, VkComponentMapping map) {
    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = image, vi.viewType = VK_IMAGE_VIEW_TYPE_2D, vi.format = format;
    vi.components = map, vi.subresourceRange = {aspect, 0, 1, 0, 1};
    VkImageView v = VK_NULL_HANDLE;
    return vkCreateImageView(dev.device, &vi, nullptr, &v) == VK_SUCCESS ? v : VK_NULL_HANDLE;
}
const BeforeImage* before_image(const DlImage& d) {
    const VkComponentMapping map = image_swizzle(d.im, {});
    for (const BeforeImage& b : befores)
        if (b.format == (VkFormat)d.format && b.w == d.w && b.h == d.h && !std::memcmp(&b.map, &map, sizeof map)) return &b;
    BeforeImage b;
    b.map = map;
    b.format = (VkFormat)d.format, b.aspect = d.im->aspect, b.w = d.w, b.h = d.h;
    VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ci.imageType = VK_IMAGE_TYPE_2D, ci.format = b.format, ci.extent = {b.w, b.h, 1};
    ci.mipLevels = ci.arrayLayers = 1, ci.samples = VK_SAMPLE_COUNT_1_BIT, ci.tiling = VK_IMAGE_TILING_OPTIMAL;
    ci.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    if (!mem_image(ci, b.image, b.mem)) return logf("dlist view: no image for a %ux%u %s copy", b.w, b.h, format_name((VkFormat)d.format)), nullptr;
    const bool ds = b.aspect & (VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT);
    b.view = make_view(b.image, b.format, ds ? (b.aspect & VK_IMAGE_ASPECT_DEPTH_BIT ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_STENCIL_BIT) : VK_IMAGE_ASPECT_COLOR_BIT, map);
    if (b.aspect & VK_IMAGE_ASPECT_STENCIL_BIT) b.sview = make_view(b.image, b.format, VK_IMAGE_ASPECT_STENCIL_BIT, map);
    befores.push_back(b);
    return &befores.back();
}
/// d copied into its before image as the GPU holds it now (a replay cut short has run)
const BeforeImage* copy_before(const DlImage& d) {
    const BeforeImage* b = before_image(d);
    if (!b) return nullptr;
    VkCommandBuffer cb = gpu.begin();
    if (!cb) return nullptr;
    VkImageMemoryBarrier2 ib{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};   // (its content is replaced whole)
    ib.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, ib.dstStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
    ib.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    ib.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, ib.newLayout = VK_IMAGE_LAYOUT_GENERAL;
    ib.srcQueueFamilyIndex = ib.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    ib.image = b->image, ib.subresourceRange = {b->aspect, 0, 1, 0, 1};
    VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dep.imageMemoryBarrierCount = 1, dep.pImageMemoryBarriers = &ib;
    vkCmdPipelineBarrier2(cb, &dep);
    const VkImageCopy c{{b->aspect, d.level, d.layer, 1}, {0, 0, 0}, {b->aspect, 0, 0, 1}, {0, 0, 0}, {d.w, d.h, 1}};
    vkCmdCopyImage(cb, d.im->image, VK_IMAGE_LAYOUT_GENERAL, b->image, VK_IMAGE_LAYOUT_GENERAL, 1, &c);
    return gpu.send() ? b : nullptr;
}
/// The bytes of d's pixel (x, y) as the GPU holds it now: its colour or depth, and its stencil (32 bytes, zero past them)
bool read_pixel(const DlImage& d, int x, int y, std::vector<uint8_t>& out) {
    VkCommandBuffer cb = gpu.begin();
    if (!cb) return false;
    static const auto fill = (PFN_vkCmdFillBuffer)vkGetDeviceProcAddr(dev.device, "vkCmdFillBuffer");
    fill(cb, gpu.buf, 0, 64, 0);
    gpu.barrier(VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    VkBufferImageCopy c[2]{};
    uint32_t n = 0;
    const VkImageAspectFlags a = d.im->aspect;
    for (const VkImageAspectFlags one : {VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_ASPECT_STENCIL_BIT}) {
        if (!(a & one)) continue;
        c[n].bufferOffset = one == VK_IMAGE_ASPECT_STENCIL_BIT ? 16 : 0;
        c[n].imageSubresource = {one, d.level, d.layer, 1};
        c[n].imageOffset = {x, y, 0};
        c[n].imageExtent = {1, 1, 1};
        n++;
    }
    vkCmdCopyImageToBuffer(cb, d.im->image, VK_IMAGE_LAYOUT_GENERAL, gpu.buf, n, c);
    if (!gpu.send()) return false;
    out.assign(gpu.map, gpu.map + 32);
    return true;
}
void release_gpu() {
    {
        std::lock_guard qk(dev.queue_mu);   // (a present's command buffer may still read a before image or the view's)
        sync_send_handed();
        vkDeviceWaitIdle(dev.device);
    }
    overlay_close();
    for (BeforeImage& b : befores) {
        if (b.view) vkDestroyImageView(dev.device, b.view, nullptr);
        if (b.sview) vkDestroyImageView(dev.device, b.sview, nullptr);
        mem_image_free(b.image, b.mem);
    }
    befores.clear();
    gpu.release();
}

/// The pixel history: the view's image's writers up to the step, from the last back, each tried by a replay cut just
/// before it; the first whose pixel differs from the pixel at the step is the last command that changed it
struct Search {
    bool active = false;
    DlCtl c;   // (the control at the request: its mutes hold for every replay tried)
    int32_t img = -1;
    int x = 0, y = 0;
    std::vector<int64_t> cand;
    size_t left = 0;
    std::vector<uint8_t> now;
} search;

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

void dlview_present(uint64_t n, const vk::Texture* t, const int crop[4]) {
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
    const vk::Texture tex = *t;
    int c[4]{};
    if (crop) std::memcpy(c, crop, sizeof c);
    gpu_queue* const queue = held.subs.back().first;
    {
        auto mm = std::make_shared<DlModel>();
        Builder{*mm}.build(held);
        std::lock_guard lk(mu);
        ctl = scripted = DlCtl{};
        scripted.step = pick_draw(dbg_value(SET_DBG_DLIST_STEP), *mm);
        scripted.hl = pick_draw(dbg_value(SET_DBG_DLIST_HL), *mm);
        scripted.mute = parse_mute(dbg_value(SET_DBG_DLIST_MUTE), *mm);
        scripted.sel = scripted.hl >= 0 ? scripted.hl : scripted.step;
        scripted.pin = parse_target(dbg_value(SET_DBG_DLIST_TARGET), *mm);
        auto on = [](const char* v) { return v && *v && std::strcmp(v, "0"); };
        scripted.follow = on(dbg_value(SET_DBG_DLIST_FOLLOW));
        if (const char* dv = dbg_value(SET_DBG_DLIST_DIFF); on(dv)) scripted.diff = std::strcmp(dv, "before") ? 1 : 2;
        if (const char* pv = dbg_value(SET_DBG_DLIST_PIXEL); pv && *pv && std::sscanf(pv, "%d,%d", &scripted.px, &scripted.py) == 2) scripted.pick = 1;
        report = DlReport{};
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
        {
            size_t lists = 0, deep = 0;
            for (const int32_t k : mm->event_node) lists += k < 0 || mm->nodes[k].kind != DlNode::Action, deep += k < 0;
            logf("dlist view: %zu events where a replay can be cut: %lld commands, %zu calls and submissions of lists not captured (%zu nested too deep for the tree)",
                 mm->event_node.size(), (long long)mm->actions, lists, deep);
        }
        for (const int32_t i : mm->targets) {
            std::string ws;   // (the first writers, by number: what a script steps to)
            for (size_t k = 0; k < mm->images[i].writers.size() && k < 12; k++) ws += " #" + std::to_string(mm->images[i].writers[k]);
            if (mm->images[i].writers.size() > 12) ws += " ...";
            logf("dlist view: target %s: %zu commands write it:%s", mm->images[i].name.c_str(), mm->images[i].writers.size(), ws.c_str());
        }
        if (apply_after) logf("dlist view: the step, highlight and mutes apply from the %lld-th present held on", (long long)apply_after);
    }
    gpu_finish();   // (the frame ran: what it wrote is what each replay starts from)
    keep_writes(held);
    state.store(Frozen);
    uint64_t fence = 0;
    int64_t frames = 0, last_skipped = -1;
    int32_t last_view = -2;
    std::vector<std::pair<int64_t, int64_t>> before_mute;   // (the mutes the before image was copied under)
    int64_t plain_cut = -1;                                 // (the cut and the mutes the copy without the highlight is of)
    std::vector<std::pair<int64_t, int64_t>> plain_mute;
    const std::shared_ptr<const DlModel> mdl = dlview_model();
    /// A replay cut short (no action from #cut on, no highlight, nothing presented), waited for: what the view's copies read
    auto cut_replay = [&](const DlCtl& c, int64_t cut) {
        DlCtl plain = c;
        plain.hl = -1;
        for (const Kept& k : kept) vk::WriteMemory(k.addr, k.bytes.data(), k.bytes.size());
        int64_t sk = 0;
        std::string runs;
        replay(held, queue, plain, cut, sk, runs);
        fence = gpu_queue_fence(queue);
        gpu_fence_wait(fence, 2000000000ull);
    };
    auto next = clk::now();
    while (!close_asked.load()) {
        const auto now = clk::now();
        if (next > now) std::this_thread::sleep_for(next - now);
        next = std::max(next, now) + std::chrono::microseconds(16667);
        DlCtl cc;
        {
            std::lock_guard lk(mu);
            if (apply_after && frames == apply_after) ctl = scripted;
            cc = ctl;
        }
        if (cc.diff) cc.hl = -1;   // (the diff shows the command's pixels; a highlight would count as changed)
        auto ev_of = [&](int64_t a) { return mdl->nodes[mdl->action_node[a]].ev; };   // (an action's event: where a replay is cut)
        const int64_t cut_now = cc.step < 0 || cc.step >= (int64_t)mdl->action_node.size() ? INT64_MAX : ev_of(cc.step) + 1;
        const int32_t view = dlview_view_of(*mdl, cc);
        if (view != last_view)
            logf("dlist view: present %llu: the view shows %s%s", (unsigned long long)present_count() + 1, view >= 0 ? mdl->images[view].name.c_str() : "nothing",
                 view < 0 ? "" : cc.pin >= 0 ? " (pinned)" : " (follow)"), last_view = view;
        // (the diff's before image: the view's image copied after a replay cut just before the diff's command)
        if (cc.diff && view >= 0 && mdl->images[view].shown) {
            const int64_t at = dlview_diff_at(*mdl, cc);
            if (at >= 0 && (report.before_img != view || report.before_at != at || before_mute != cc.mute)) {
                cut_replay(cc, cut_now);   // (the replay before it as the shown one's: what a frame carries over is alike)
                cut_replay(cc, ev_of(at));
                const BeforeImage* b = copy_before(mdl->images[view]);
                std::lock_guard lk(mu);
                report.before = b ? b->view : VK_NULL_HANDLE, report.before_stencil = b ? b->sview : VK_NULL_HANDLE;
                report.before_img = view, report.before_at = at;
                report.plain_img = -1;   // (its copy may have been in the same image)
                before_mute = cc.mute;
                logf("dlist view: %s as it was before #%lld copied for the diff%s", mdl->images[view].name.c_str(), (long long)at, b ? "" : ": not made");
            }
        }
        // (the highlight is drawn into the frame's own images: the view reads its image from a replay without it)
        const bool highlighted = cc.hl >= 0 && cc.hl < (int64_t)mdl->action_node.size() && ev_of(cc.hl) < cut_now;
        if (highlighted && view >= 0 && mdl->images[view].shown && (report.plain_img != view || plain_cut != cut_now || plain_mute != cc.mute)) {
            cut_replay(cc, cut_now);
            const BeforeImage* b = copy_before(mdl->images[view]);
            std::lock_guard lk(mu);
            report.plain = b ? b->view : VK_NULL_HANDLE, report.plain_stencil = b ? b->sview : VK_NULL_HANDLE;
            report.plain_img = view, report.before_img = -1;   // (the before copy may have been in the same image)
            plain_cut = cut_now, plain_mute = cc.mute;
        }
        {
            std::lock_guard lk(mu);
            report.highlighted = highlighted;
        }
        // (the pixel history: a new request starts it, then each present tries its writers for up to 50 ms)
        if (cc.pick != report.pick) {
            search = Search{};
            const DlImage* d = view >= 0 ? &mdl->images[view] : nullptr;
            // (a block-compressed texture is no target: no command of the frame changes a pixel of it)
            const bool ok = d && d->shown && d->im->bw <= 1 && d->im->bh <= 1 && cc.px >= 0 && cc.py >= 0 && (uint32_t)cc.px < d->w && (uint32_t)cc.py < d->h;
            if (ok) {   // (the image's writers and the lists not captured, which may write it: events, in order)
                for (const int64_t w : d->writers)
                    if (ev_of(w) < cut_now) search.cand.push_back(ev_of(w));
                for (size_t e = 0; e < mdl->event_node.size() && (int64_t)e < cut_now; e++) {
                    const int32_t k = mdl->event_node[e];
                    if (k < 0 || mdl->nodes[k].kind != DlNode::Action) search.cand.push_back((int64_t)e);
                }
                std::sort(search.cand.begin(), search.cand.end());
                cut_replay(cc, cut_now);
                search.active = read_pixel(*d, cc.px, cc.py, search.now);
                search.c = cc, search.img = view, search.x = cc.px, search.y = cc.py, search.left = search.cand.size();
            }
            std::lock_guard lk(mu);
            report.pick = cc.pick, report.pick_img = view, report.pick_x = cc.px, report.pick_y = cc.py;
            report.found = -1, report.probed = 0, report.of = search.cand.size(), report.done = !search.active;
            if (!ok) logf("dlist view: pixel %d,%d: not in the view's image, or that is block-compressed", cc.px, cc.py);
        }
        if (search.active) {
            const DlImage& d = mdl->images[search.img];
            const auto until = clk::now() + std::chrono::milliseconds(50);
            int64_t found = -1;   // (an event)
            size_t probed = 0;
            std::vector<uint8_t> px;
            while (search.left && clk::now() < until) {
                const int64_t c = search.cand[search.left - 1];
                cut_replay(search.c, c);
                if (!read_pixel(d, search.x, search.y, px)) {
                    search.left = 0;
                    break;
                }
                probed++;
                if (px != search.now) {   // (the command's doing, or a drift between the replays: tried again side by side)
                    std::vector<uint8_t> with;
                    cut_replay(search.c, c + 1);
                    const bool read = read_pixel(d, search.x, search.y, with);
                    cut_replay(search.c, c);
                    if (!read || !read_pixel(d, search.x, search.y, px)) {
                        search.left = 0;
                        break;
                    }
                    if (px != with) {
                        found = c;
                        break;
                    }
                    search.now = px;
                }
                search.left--;
            }
            std::lock_guard lk(mu);
            report.probed += probed;
            if (found >= 0 || !search.left) {
                search.active = false;
                const int32_t node = found >= 0 ? mdl->event_node[found] : -1;
                report.found = node, report.done = true;
                if (found >= 0)
                    logf("dlist view: pixel %d,%d of %s: last changed by %s (%zu of %zu events up to the step tried: its writers and the lists not captured)",
                         search.x, search.y, d.name.c_str(), node >= 0 ? mdl->nodes[node].text.c_str() : ("a list not captured, nested too deep (event " + std::to_string(found) + ")").c_str(), report.probed, report.of);
                else
                    logf("dlist view: pixel %d,%d of %s: no command up to the step changed it (%zu events tried)", search.x, search.y, d.name.c_str(), report.probed);
            }
        }
        for (const Kept& k : kept) vk::WriteMemory(k.addr, k.bytes.data(), k.bytes.size());
        int64_t skipped = 0;
        std::string runs;
        const vk::Texture* shown = replay(held, queue, cc, cut_now, skipped, runs);
        if (skipped != last_skipped || frames == 0)
            logf("dlist view: present %llu: step %lld, highlight %lld, %zu mutes: %lld commands not run%s%s", (unsigned long long)present_count() + 1,
                 (long long)cc.step, (long long)cc.hl, cc.mute.size(), (long long)skipped, skipped ? ":" : "", runs.c_str()), last_skipped = skipped;
        // (the panel's view reads any image the frame writes in the present's command buffer, on the graphics queue, and
        // the next replay's compute lists write them on theirs: neither is ordered against the other queue, so each is
        // waited for here)
        fence = gpu_queue_fence(queue);
        gpu_fence_wait(fence, 2000000000ull);
        static const int whole[4] = {0, 0, 0, 0};
        present(queue, shown ? *shown : tex, shown ? whole : c);
        sync_wait_value(sync_send(0), 2000000000ull);
        frames++;
        if (close_after && frames >= close_after) close_asked.store(true);
    }
    close_asked.store(false);
    for (auto& [q, ls] : held.subs)
        for (List* l : ls) list_unref(l);
    held = DlFrame{};
    kept.clear();
    release_gpu();
    search = Search{};
    for (const DlImage& d : mdl->images) image_unhold(d.im);
    {
        std::lock_guard lk(mu);
        model.reset();
        report = DlReport{};
    }
    state.store(Idle);
    dlview_armed.store(false);
    logf("dlist view: closed after %lld presents; the game goes on", (long long)frames);
    inside = false;
}

int32_t dlview_view_of(const DlModel& m, const DlCtl& c) {
    if (c.pin >= 0 && c.pin < (int32_t)m.images.size()) return c.pin;
    if (!c.follow) return -1;
    const int64_t a = c.sel >= 0 ? c.sel : c.step;
    if (a < 0 || a >= (int64_t)m.action_node.size()) return -1;
    const DlNode& d = m.nodes[m.action_node[a]];
    return d.writes.empty() ? -1 : d.writes[0];
}
int64_t dlview_diff_at(const DlModel& m, const DlCtl& c) {
    if (c.step >= 0) return c.step;
    const int32_t v = dlview_view_of(m, c);
    return v >= 0 && !m.images[v].writers.empty() ? m.images[v].writers.back() : -1;
}
DlReport dlview_report() {
    std::lock_guard lk(mu);
    return report;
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
