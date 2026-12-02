// Runs hr/port/env/env_update.cpp's scene_env_procedural_update on the cases emu.py wrote and compares bitwise: every
// hook call in order with its arguments (the engine's results and writes replayed), and every byte of the data region
// after the call. The region is mapped at emu.py's address; the port's host-model objects (env/types.h: the engine
// part at the guest offsets, the engine pointers as host members) are built from it (each guest object copied in, its
// pointers followed), the run's engine parts are copied back (with the handle's count and the queue's head), and the
// region is compared with the engine's. Byte buffers the port addresses as such (names, the flag tables' arrays, the
// ring, the d60 vectors, the light transform, the small block list) are used in place.
// Build and run: hr/port/tests/run.sh env_update [seed]
#include <sys/mman.h>

#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <unordered_map>
#include <vector>

#include "port/env/env_update.h"

using namespace hr::port::env;

namespace {

constexpr uint64_t kData = 0x10000000, kDataSize = 0x100000, kLiteral = 0x83cb8b71;
uint8_t* const g_data = reinterpret_cast<uint8_t*>(kData);

enum Tag : uint64_t {
    T_CAST = 1, T_VOLFOG, T_FLUID, T_WATER, T_SKY, T_HMAP, T_HMAPB, T_FILTER, T_SEED, T_HASH, T_READY, T_V30, T_V20,
    T_LIGHTS, T_CONSUME, T_EF8, T_VSETUP, T_PH3, T_PH4, T_C10, T_SPLIT, T_D60, T_LOCAL, T_CA8, T_VBLOCKS, T_GATHER,
    T_LOCK, T_UNLOCK, T_SMALL, T_POWF, T_LOG10F, T_MEMCPY
};

struct Entry { uint64_t tag; std::vector<uint64_t> w; };
std::vector<Entry> g_log;
size_t g_pos;
bool g_bad;
const char* g_why;
uint64_t g_why_tag;

bool g_nan;   // a difference only in a NaN's sign or payload (x86's NaN choice; see main)

/// Equal, or both 32-bit words NaNs (counted apart in g_nan)
bool same_word(uint64_t a, uint64_t b) {
    if (a == b) return true;
    const float x = std::bit_cast<float>((uint32_t)a), y = std::bit_cast<float>((uint32_t)b);
    if ((a >> 32) == (b >> 32) && x != x && y != y) return g_nan = true;
    return false;
}

const uint64_t* next(uint64_t tag, std::initializer_list<uint64_t> args) {
    static const uint64_t zero[64] = {};
    if (g_pos >= g_log.size() || g_log[g_pos].tag != tag) {
        if (!g_bad) g_why = "call order", g_why_tag = tag;
        g_bad = true;
        return zero;
    }
    const Entry& e = g_log[g_pos++];
    size_t i = 0;
    for (uint64_t a : args) {
        if (i >= e.w.size() || !same_word(e.w[i], a)) {
            if (!g_bad && std::getenv("EU_DEBUG"))
                std::printf("  tag %lu arg %zu: engine %#lx port %#lx\n", tag, i, i < e.w.size() ? e.w[i] : 0, a);
            if (!g_bad) g_why = "call arguments", g_why_tag = tag;
            g_bad = true;
        }
        ++i;
    }
    return e.w.data();
}

template <class T> T rdg(uint64_t a) { T v; std::memcpy(&v, reinterpret_cast<const void*>(a), sizeof v); return v; }
uint64_t q(uint64_t a) { return rdg<uint64_t>(a); }
uint32_t w(uint64_t a) { return rdg<uint32_t>(a); }
uint32_t fb(float f) { return std::bit_cast<uint32_t>(f); }
float bf(uint64_t b) { return std::bit_cast<float>((uint32_t)b); }

// ---- the host objects of a case and their guest addresses ----
struct Range { uint64_t size, guest; bool writeback; };
std::map<uintptr_t, Range> g_ranges;          // host start -> its guest object
std::vector<std::shared_ptr<void>> g_keep;    // the case's host objects
std::unordered_map<uint64_t, void*> g_memo;   // guest address (+ type tag) -> host object

/// The guest address of a host pointer: in the region as it is, inside a host object its guest counterpart, else the
/// value itself (an opaque guest pointer the port passes on)
uint64_t G(const void* p) {
    const uintptr_t h = reinterpret_cast<uintptr_t>(p);
    if (!p) return 0;
    if (h >= kData && h < kData + kDataSize) return h;
    auto it = g_ranges.upper_bound(h);
    if (it != g_ranges.begin()) {
        --it;
        if (h < it->first + it->second.size) return it->second.guest + (h - it->first);
    }
    return h;
}

template <class T> T* make() {
    auto p = std::make_shared<T>();
    g_keep.push_back(p);
    return p.get();
}
template <class T> T* make_array(size_t n) {
    std::shared_ptr<T[]> p(new T[n]());
    g_keep.push_back(std::shared_ptr<void>(p, p.get()));
    return p.get();
}
void reg(const void* host, uint64_t size, uint64_t guest, bool writeback) {
    g_ranges[reinterpret_cast<uintptr_t>(host)] = {size, guest, writeback};
}

/// The guest object at a copied into a new host T (its first gsize bytes), registered for the copy back
template <class T> T* conv(uint64_t a, uint64_t gsize = sizeof(T)) {
    if (!a) return nullptr;
    const uint64_t key = a ^ (uint64_t)typeid(T).hash_code() << 40;
    if (auto it = g_memo.find(key); it != g_memo.end()) return static_cast<T*>(it->second);
    T* t = make<T>();
    std::memcpy(static_cast<void*>(t), reinterpret_cast<const void*>(a), gsize);
    reg(t, gsize, a, true);
    g_memo[key] = t;
    return t;
}
/// n (at least 1) records of the guest stride, each copied into a host T
template <class T> T* conv_array(uint64_t a, uint32_t count, uint64_t stride) {
    const uint32_t n = count ? count : 1;
    T* t = make_array<T>(n);
    for (uint32_t i = 0; i < n; i++) {
        std::memcpy(static_cast<void*>(&t[i]), reinterpret_cast<const void*>(a + i * stride), stride);
        reg(&t[i], stride, a + i * stride, true);
    }
    return t;
}

std::unordered_map<uint64_t, ParamNode*> g_nodes;
std::unordered_map<uint64_t, uint64_t> g_node_class;
ParamNode* node(uint64_t a) {
    if (!a) return nullptr;
    auto it = g_nodes.find(a);
    if (it == g_nodes.end()) { std::printf("unknown node %#lx\n", a); std::exit(2); }
    return it->second;
}
ParamGroup group(uint64_t g, bool head);
const ParamGroup* group_ptr(uint64_t g) {
    if (!g) return nullptr;
    ParamGroup* p = make<ParamGroup>();
    *p = group(g, false);
    return p;
}
ParamGroup group(uint64_t g, bool) {
    ParamGroup r;
    r.count = w(g + 8);
    const uint32_t n = r.count >= 1 && r.count < 8 ? r.count : 1;
    ParamNode** arr = make_array<ParamNode*>(n);
    for (uint32_t i = 0; i < n; i++) arr[i] = node(q(q(g + 0x10) + 8 * i));
    r.nodes = arr;
    r.next = group_ptr(q(g + 0x18));
    return r;
}

struct Built {
    Scene* scene;
    Frame* frame;
    View* view;
    Globals g;
    ParamHandle* handle;
    uint64_t handle_guest;
    ReleaseQueue* queue;
    uint64_t queue_guest;
    char literal[32];
};

void build(uint64_t S, uint64_t args, const uint64_t glob[10], Built& b) {
    // the nodes first (all of them), then their members
    for (auto& [a, c] : g_node_class) {
        ParamNode* n = make<ParamNode>();
        std::memcpy(n->bytes, reinterpret_cast<const void*>(a), 0x400);
        reg(n, 0x400, a, true);
        g_nodes[a] = n;
    }
    for (auto& [a, c] : g_node_class) {
        ParamNode* n = g_nodes[a];
        n->has_parent = q(a + 0x10);
        if (uint64_t l = q(a + 0x18)) {
            ParamLink* link = make<ParamLink>();
            link->parent = reinterpret_cast<const ParamObject*>(q(l));
            link->generation = w(l + 0xc);
            n->parent_link = link;
        }
        n->parent_generation = w(a + 0x20);
        if (c == 1) {
            n->water_fog = node(q(a + 0x38));
            n->entries = group(a + 0x48, true);
        } else if (c == 3) {
            n->height_map_param = reinterpret_cast<const void*>(q(a + 0x168));
            n->children = group(a + 0x200, true);
        }
    }
    Scene* s = conv<Scene>(S, 0x1600);
    b.scene = s;
    {
        const uint64_t co = q(S + 0xb28);
        s->cascade_object = reinterpret_cast<const void*>(co);
        s->cascade_count = w(co + 0x10);
        s->cascades = conv_array<CascadeRecord>(q(co + 0x18), s->cascade_count, 0x7408);
    }
    const uint64_t sun = q(S + 0xb30);
    s->sun = conv<Sun>(sun, 0x100);
    s->sun_views = conv_array<SunViewRecord>(q(sun + 0x18), w(sun + 0x10), 0x10);
    s->phase3_object = reinterpret_cast<const void*>(q(S + 0xb60));
    s->fluid = conv<Fluid>(q(S + 0xb68), 0x2900);
    {
        const uint64_t o = q(S + 0xb78);
        s->b78_object = reinterpret_cast<const void*>(o);
        s->b78_count = w(o + 8);
        s->b78_records = conv_array<B78Record>(q(o + 0x10), s->b78_count, 0x28);
    }
    s->b90 = conv<B90Object>(q(S + 0xb90), 0x30);
    s->phase4_object = reinterpret_cast<const void*>(q(S + 0xba0));
    s->local_shadow = conv<LocalDepthShadow>(q(S + 0xba8), 0xc30);
    s->c00 = conv<C00Object>(q(S + 0xc00), 0x320);
    s->c10 = conv<C10Object>(q(S + 0xc10), 0x40);
    {
        const uint64_t vb = q(S + 0xc18);
        s->view_blocks = reinterpret_cast<const void*>(vb);
        s->view_block_count = (int32_t)w(vb + 0x18);
        s->view_block_list = reinterpret_cast<void* const*>(q(vb + 0x20));
    }
    const uint64_t vf = q(S + 0xc50);
    s->volume_fog = conv<VolumeFog>(vf, 0x1300);
    s->volume_fog_context = conv<VolumeFogContext>(q(vf + 0x1250), 0x200);
    s->water_surface = conv<WaterSurface>(q(S + 0xc58), 0x1d0);
    s->c60 = conv<C60Object>(q(S + 0xc60), 0x2a0);
    for (int k = 0; k < 2; k++) {
        const uint64_t a = q(S + (k ? 0xca0 : 0xc98));
        Sky* sky = conv<Sky>(a, 0xc00);
        sky->fog_settings = conv<SkyFogSettings>(q(a + 0x528), 0xb78);
        (k ? s->sky : s->sky_source) = sky;
    }
    if (uint64_t ca8 = q(S + 0xca8)) {
        s->ca8_object = reinterpret_cast<void*>(ca8);
        s->ca8 = conv<Ca8Object>(ca8, 0x1f0);
        s->ca8_records = conv_array<Ca8Record>(q(ca8 + 0x1c8), w(ca8 + 0x1c0), 0x388);
    }
    s->env_param = node(q(q(S + 0xd28) + 0x150));
    s->lod_param = node(q(q(S + 0xd50) + 0x150));
    s->ef8_object = reinterpret_cast<const void*>(q(S + 0xef8));
    s->item_count = w(S + 0x988);
    s->items = conv_array<Item>(q(S + 0x990), s->item_count, 0x8d0);
    for (uint32_t i = 0; i < (s->item_count ? s->item_count : 1); i++) {
        const uint64_t a = q(S + 0x990) + i * 0x8d0;
        Item& it = s->items[i];
        it.unk_08_object = reinterpret_cast<const void*>(q(a + 8));
        it.unk_10_object = reinterpret_cast<const void*>(q(a + 0x10));
        if (uint64_t o = q(a + 8))
            for (int k = 0; k < 3; k++) it.unk_08_position[k] = rdg<float>(o + 0x38 + 4 * k);
    }
    s->light_state = conv<LightState>(q(S + 0x9a8), 0x1b0);

    // the frame
    const uint64_t Fa = q(args), Va = q(args + 8);
    Frame* f = conv<Frame>(Fa, 0x3c00);
    b.frame = f;
    f->shadow_record_count = w(Fa + 0x130);
    f->shadow_records = conv_array<ShadowRecord>(q(Fa + 0x138), f->shadow_record_count, 0x5548);
    {
        const uint32_t n = f->shadow_record_count ? f->shadow_record_count : 1;
        f->shadow_record_links = make_array<Frame::ShadowRecordLinks>(n);
        for (uint32_t i = 0; i < n; i++) {
            const uint64_t r = q(Fa + 0x138) + i * 0x5548;
            Frame::ShadowRecordLinks& l = f->shadow_record_links[i];
            const uint64_t C = q(r + 0x5f0);
            l.caster_record = reinterpret_cast<const void*>(C);
            if (C) {
                l.caster_record_mem = conv<CasterRecord>(C, 0x90);
                l.caster_80 = reinterpret_cast<const void*>(q(C + 0x80));
                l.caster_1f0 = reinterpret_cast<const void*>(q(C + 0x1f0));
                if (l.caster_1f0) l.caster_1f0_160 = reinterpret_cast<const void*>(q(q(C + 0x1f0) + 0x160));
                l.light_transform = reinterpret_cast<const float*>(q(C + 0x78));
            }
            if (uint64_t x = q(r + 0x5f8)) l.light_set = conv<LightSet>(q(x + 0x100), 0x50);
        }
    }
    f->light_list = conv<LightList>(q(Fa + 0x168), 0x1100);
    f->d60_count = w(Fa + 0xd58);
    f->d60_records = conv_array<D60Record>(q(Fa + 0xd60), f->d60_count, 0x15d0);
    {
        const uint32_t n = f->d60_count ? f->d60_count : 1;
        const float** v = make_array<const float*>(n);
        for (uint32_t i = 0; i < n; i++) v[i] = reinterpret_cast<const float*>(q(q(Fa + 0xd60) + i * 0x15d0 + 0x378));
        f->d60_vectors = v;
    }
    f->cf8 = conv<Cf8Object>(q(Fa + 0xcf8), 0x530);
    f->a58 = conv<A58Object>(q(Fa + 0x1a58), 0x1200);
    if (uint64_t a70 = q(Fa + 0x1a70)) {
        f->a70 = conv<A70Object>(a70, 0x2c0);
        f->a70_records = conv_array<A70Record>(q(a70 + 0x1c8), w(a70 + 0x1c0), 0x140);
    }
    f->b28 = conv<B28Object>(q(Fa + 0x1b28), 0x2c0);
    {
        const uint64_t vr = q(Fa + 0x1b70);
        f->view_records = make<Frame::ViewRecords>();
        f->view_records->count = w(vr + 8);
        f->view_records->records = conv_array<FrameViewRecord>(q(vr + 0x10), w(vr + 8), 0x53d8);
    }
    f->record_3280_count = w(Fa + 0x3278);
    f->records_3280 = conv_array<Record3280>(q(Fa + 0x3280), f->record_3280_count, 0x830);
    f->f30f0 = conv<F30f0Object>(q(Fa + 0x30f0), 0xb40);

    // the view
    View* v = conv<View>(Va, 0x5600);
    b.view = v;
    v->cameras = conv_array<Camera>(q(Va + 0x18), 3, 0x480);
    if (uint64_t st = q(Va + 0x600)) {
        v->state_object = reinterpret_cast<const void*>(st);
        std::memcpy(static_cast<void*>(&v->state), reinterpret_cast<const void*>(st), 0x130);
    }

    // the globals
    Globals& g = b.g;
    g.player = conv<Player>(glob[0], 0x300);
    g.handle_owner = reinterpret_cast<const void*>(glob[1]);
    b.handle = nullptr;
    if (uint64_t H = q(glob[1] + 0x38)) {
        ParamHandle* h = make<ParamHandle>();
        h->object = reinterpret_cast<const ParamObject*>(q(H + 0x150));
        h->node = node(q(H + 0x150));
        h->ref_count = w(H + 0x164);
        h->name = reinterpret_cast<char*>(q(H + 0x38));
        h->name_size = (int32_t)w(H + 0x40);
        reg(h, sizeof *h, H, false);
        b.handle = h;
        b.handle_guest = H;
    }
    g.handle = b.handle;
    {
        const uint64_t T = glob[2];
        FlagTable* t = make<FlagTable>();
        t->values = reinterpret_cast<const FlagValue*>(q(T + 0x18));
        t->value_count = w(T + 0x10);
        t->slots = reinterpret_cast<const uint32_t*>(q(T + 0x20));
        t->slot_count = w(T + 0x2c);
        t->object_count = w(T + 0x70);
        const uint32_t n = t->object_count && t->object_count < 8 ? t->object_count : 1;
        FlagObject* o = make_array<FlagObject>(n);
        for (uint32_t i = 0; i < n; i++) {
            const uint64_t a = q(T + 0x78) + 0x40 * i;
            o[i].vtable = reinterpret_cast<const void*>(q(a));
            o[i].value = reinterpret_cast<const uint32_t*>(q(a + 0x28));
            reg(&o[i], sizeof o[i], a, false);
        }
        t->objects = o;
        t->object_slots = reinterpret_cast<const uint32_t*>(q(T + 0x80));
        t->object_slot_count = w(T + 0x8c);
        g.flag_table = t;
    }
    g.e898 = conv<E898Object>(glob[3], 0x4d8);
    g.event = reinterpret_cast<const void*>(glob[4]);
    if (glob[4]) {
        if (uint64_t no = q(glob[4] + 0x68)) {
            g.event_name_object = reinterpret_cast<const void*>(no);
            const uint64_t buf = q(no + 8);
            g.event_name_is_literal = buf == kLiteral;
            std::memcpy(b.literal, "Dm_SY_Ocarina", 14);
            g.event_name = g.event_name_is_literal ? b.literal : reinterpret_cast<char*>(buf);
            g.event_name_size = (int32_t)w(no + 0x10);
        }
    }
    g.light_set_owner = reinterpret_cast<const void*>(glob[5]);
    {
        const uint64_t Q = glob[6];
        ReleaseQueue* r = make<ReleaseQueue>();
        r->filter = reinterpret_cast<const void*>(q(Q + 0x18));
        r->capacity = (int32_t)w(Q + 0x60);
        r->ring = reinterpret_cast<uint64_t*>(q(Q + 0x68));
        r->head = (int32_t)w(Q + 0x70);
        r->tail = (int32_t)w(Q + 0x74);
        g.release_queue = r;
        b.queue = r;
        b.queue_guest = Q;
    }
    g.caster_fallback = reinterpret_cast<const void*>(glob[7]);
    g.view_setup_a = reinterpret_cast<const void*>(glob[8]);
    g.view_setup_b = reinterpret_cast<const void*>(glob[9]);
}

void write_back(const Built& b) {
    for (auto& [h, r] : g_ranges)
        if (r.writeback) std::memcpy(reinterpret_cast<void*>(r.guest), reinterpret_cast<const void*>(h), r.size);
    if (b.handle) std::memcpy(reinterpret_cast<void*>(b.handle_guest + 0x164), &b.handle->ref_count, 4);
    std::memcpy(reinterpret_cast<void*>(b.queue_guest + 0x70), &b.queue->head, 4);
    std::memcpy(reinterpret_cast<void*>(b.queue_guest + 0x74), &b.queue->tail, 4);
}

template <class T> bool rd(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }

}  // namespace

// ---- the hooks: the engine's calls replayed ----
namespace hr::port::env {
float math_powf(float x, float y) { return bf(next(T_POWF, {fb(x), fb(y)})[2]); }
float math_log10f(float x) { return bf(next(T_LOG10F, {fb(x)})[1]); }
void libc_memcpy(void* dst, const void* src, uint64_t n) {
    const uint64_t* e = next(T_MEMCPY, {G(dst), n});
    if (!g_bad && std::memcmp(e + 2, src, 0) == 0) {
        std::vector<uint32_t> want((n + 3) / 4), got((n + 3) / 4);
        for (size_t i = 0; i < want.size(); i++) want[i] = (uint32_t)e[2 + i];
        std::memcpy(got.data(), src, n);
        // a fog record (0x74 bytes): byte 7 is never written, the engine copies its stack's byte (see main)
        if (n == 0x74) got[1] = (got[1] & 0x00ffffffu) | (want[1] & 0xff000000u);
        for (size_t i = 0; i < got.size(); i++)
            if (!same_word(got[i], want[i])) {
                if (std::getenv("EU_DEBUG"))
                    std::printf("  memcpy %#lx +%#zx: engine %08x port %08x\n", G(dst), 4 * i, want[i], got[i]);
                g_bad = true, g_why = "memcpy bytes", g_why_tag = T_MEMCPY;
            }
        if (n == 0x74) {
            std::memcpy(dst, src, n);
            std::memcpy(static_cast<uint8_t*>(dst) + 7, reinterpret_cast<const uint8_t*>(&want[1]) + 3, 1);
            return;
        }
    }
    std::memcpy(dst, src, n);
}
const ParamNode* cast_param_object(const ParamObject* object, ParamType type) {
    return node(next(T_CAST, {G(object), (uint64_t)type})[2]);
}
void volume_fog_update(VolumeFog* fog, Frame* frame, View* view) { next(T_VOLFOG, {G(fog), G(frame), G(view)}); }
void fluid_update(Fluid* fluid, Frame* frame, View* view) {
    const uint64_t* e = next(T_FLUID, {G(fluid), G(frame), G(view)});
    for (int i = 0; i < 8; i++) fluid->grid_words[i].set_bits((uint32_t)e[3 + i]);
}
void water_surface_sim_update(const WaterSurface* water, Frame* frame, View* view) {
    const uint64_t* e = next(T_WATER, {G(water), G(frame), G(view)});
    for (int i = 0; i < 4; i++) const_cast<WaterSurface*>(water)->words[i].set_bits((uint32_t)e[3 + i]);
}
void sky_atmosphere_update(Sky* sky, uint32_t view_index, const Camera* camera, float s0, float s1) {
    next(T_SKY, {G(sky), view_index, G(camera), fb(s0), fb(s1)});
}
void scene_env_height_map_params(float y, Raw<float>* p0, Raw<float>* p1, const void* hmp, uint32_t layer) {
    const uint64_t* e = next(T_HMAP, {G(p0), G(p1), G(hmp), layer, fb(y)});
    for (int i = 0; i < 4; i++) p0[i].set_bits((uint32_t)e[5 + i]), p1[i].set_bits((uint32_t)e[9 + i]);
}
void scene_env_height_map_params_b(float y, uint8_t* p0, uint8_t* p1, const void* hmp) {
    const uint64_t* e = next(T_HMAPB, {G(hmp), fb(y)});
    for (int i = 0; i < 4; i++) {
        const uint32_t a = (uint32_t)e[2 + i], c = (uint32_t)e[6 + i];
        std::memcpy(p0 + 4 * i, &a, 4);
        std::memcpy(p1 + 4 * i, &c, 4);
    }
}
uint64_t util_hash_murmur64a_cstr(const char* s, uint64_t seed) { return next(T_HASH, {G(s), seed})[2]; }
bool release_queue_accepts(const void* filter, const ParamHandle* h) {
    const uint64_t* e = next(T_FILTER, {G(filter), G(h)});
    if (e[3]) const_cast<ParamHandle*>(h)->ref_count = (uint32_t)e[4];
    return e[2] & 1;
}
uint64_t handle_hash_seed(const ParamObject* object) { return next(T_SEED, {G(object)})[1]; }
int32_t flag_object_ready_count(const FlagObject* object) { return (int32_t)next(T_READY, {G(object)})[1]; }
float caster_value_30(const void* caster) { return bf(next(T_V30, {G(caster)})[1]); }
float caster_value_20(const void* caster) { return bf(next(T_V20, {G(caster)})[1]); }
const void* cast_shadow_caster(const void* object) {
    return reinterpret_cast<const void*>(next(T_CAST, {G(object), (uint64_t)ParamType::kShadowCaster})[2]);
}
void scene_env_procedural_lights(Scene* scene, Item* item, uint32_t view_index) {
    next(T_LIGHTS, {G(scene), G(scene) + 0x9a8, G(item) + 0x20, view_index});
}
void light_set_consume(const void* owner, uint32_t view_index, LightSet* light_set, View* view) {
    next(T_CONSUME, {G(owner), view_index, G(light_set), G(view)});
}
void ef8_object_update(const void* object, Frame* frame, View* view) { next(T_EF8, {G(object), 0, G(frame), G(view)}); }
void view_setup_refresh(View* view, const void* a5, const void* a6) {
    next(T_VSETUP, {G(view), 0, 0, 0, 0, G(a5), G(a6)});
}
void phase3_update(const void* object, Frame* frame, View* view) { next(T_PH3, {G(object), G(frame), G(view)}); }
void phase4_update(const void* object, View* view, const void* a2, const void* a3) {
    next(T_PH4, {G(object), G(view), G(a2), G(a3)});
}
void phase4_c10_update(C10Object* c10, uint32_t view_index) { next(T_C10, {G(c10), view_index}); }
void sun_shadow_split_update(Sun* sun, uint32_t view_index, const uint8_t* camera_60, uint8_t* cascade_area,
                             CascadeRecord* cascade, B28Object* b28) {
    next(T_SPLIT, {G(sun), view_index, G(camera_60), G(cascade_area), G(cascade), G(b28)});
}
void d60_record_update(uint8_t* p) { next(T_D60, {G(p)}); }
void light_local_shadow_update(LocalDepthShadow* shadow, View* view, uint32_t view_index, const uint8_t* camera_60,
                               uint8_t* cascade_area, const float position[3], float s0, float s1) {
    next(T_LOCAL, {G(shadow), G(view), view_index, G(camera_60), G(cascade_area), fb(position[0]), fb(position[1]),
                   fb(position[2]), fb(s0), fb(s1)});
}
void ca8_update(void* object, uint32_t view_index) { next(T_CA8, {G(object), view_index}); }
void view_blocks_update(const void* view_blocks, View* view, const void* phase4_object) {
    next(T_VBLOCKS, {G(view_blocks), G(view), G(phase4_object) + 0x1c830, G(phase4_object) + 0x1c8c0});
}
void phase4_object_view0_update(const void* phase4_object) { next(T_GATHER, {G(phase4_object), 0}); }
void mutex_lock(const void* view_blocks) { next(T_LOCK, {G(view_blocks) + 0x28}); }
void mutex_unlock(const void* view_blocks) { next(T_UNLOCK, {G(view_blocks) + 0x28}); }
void ubo_view_small_block_write(void* block) { next(T_SMALL, {G(block) + 0x170}); }
}  // namespace hr::port::env

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(g_data, kDataSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != g_data)
        return std::perror("mmap"), 2;
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    std::vector<uint8_t> want(kDataSize);
    uint32_t n = 0, bad = 0;
    rd(f, n);
    uint32_t by_phase_bad[8] = {}, nan_cases = 0;
    for (uint32_t c = 0; c < n; c++) {
        std::memset(g_data, 0, kDataSize);
        uint32_t chunks = 0;
        if (!rd(f, chunks)) return 2;
        for (uint32_t k = 0; k < chunks; k++) {
            uint64_t a; uint32_t len;
            rd(f, a), rd(f, len);
            if (len && std::fread(reinterpret_cast<void*>(a), len, 1, f) != 1) return 2;
        }
        uint64_t S, args, glob[10];
        rd(f, S), rd(f, args);
        if (std::fread(glob, sizeof glob, 1, f) != 1) return 2;
        uint32_t nn = 0;
        rd(f, nn);
        g_node_class.clear();
        for (uint32_t k = 0; k < nn; k++) {
            uint64_t a, cl;
            rd(f, a), rd(f, cl);
            g_node_class[a] = cl;
        }
        uint32_t nc = 0;
        rd(f, nc);
        for (uint32_t k = 0; k < nc; k++) { uint64_t x[3]; if (std::fread(x, sizeof x, 1, f) != 1) return 2; }
        uint32_t entries = 0;
        rd(f, entries);
        g_log.assign(entries, {});
        for (auto& e : g_log) {
            uint64_t k;
            rd(f, e.tag), rd(f, k);
            e.w.resize(k);
            if (k && std::fread(e.w.data(), 8 * k, 1, f) != 1) return 2;
        }
        std::memcpy(want.data(), g_data, kDataSize);
        uint32_t nd = 0;
        rd(f, nd);
        for (uint32_t k = 0; k < nd; k++) {
            uint32_t off, val;
            rd(f, off), rd(f, val);
            std::memcpy(&want[off], &val, 4);
        }
        g_pos = 0;
        g_bad = false;
        g_nan = false;
        g_why = "";
        g_ranges.clear();
        g_keep.clear();
        g_memo.clear();
        g_nodes.clear();
        Built b{};
        build(S, args, glob, b);
        UpdateArgs ua;
        ua.frame = b.frame;
        ua.view = b.view;
        ua.phase = (int32_t)w(args + 0x10);
        scene_env_procedural_update(*b.scene, ua, b.g);
        write_back(b);
        if (!g_bad && g_pos != g_log.size()) g_bad = true, g_why = "calls missing";
        uint32_t first = 0, ndiff = 0;
        if (!g_bad) {
            for (uint32_t i = 0; i < kDataSize; i += 4) {
                uint32_t a, e;
                std::memcpy(&a, g_data + i, 4);
                std::memcpy(&e, &want[i], 4);
                if (!same_word(a, e) && !ndiff++) first = i;
            }
            if (ndiff) g_bad = true, g_why = "memory";
        }
        if (!g_bad && g_nan) nan_cases++;
        if (g_bad) {
            by_phase_bad[ua.phase >= 0 && ua.phase < 7 ? ua.phase : 7]++;
            if (bad++ < 12) {
                std::printf("case %u (phase %d) differs: %s (tag %lu, entry %zu of %zu)", c, ua.phase, g_why, g_why_tag,
                            g_pos, g_log.size());
                if (ndiff) std::printf(" %u words, first %#lx: engine %08x port %08x", ndiff, kData + first,
                                       w(reinterpret_cast<uint64_t>(&want[first])), w(kData + first));
                std::printf("\n");
            }
        }
    }
    std::printf("%u cases, %u differ\n", n, bad);
    std::printf("x86 NaN choice (a NaN's sign / payload only, counted apart): %u cases\n", nan_cases);
    if (bad)
        for (int p = 0; p < 8; p++)
            if (by_phase_bad[p]) std::printf("  phase %d: %u\n", p, by_phase_bad[p]);
    return bad != 0;
}
