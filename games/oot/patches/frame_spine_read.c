/* Game patch: what the CPU reads back from the GPU (docs/graphics/seam/frame-spine.md): with hr.spine, libs' functions
   instead of the game's. Off: the game's own functions. With hr.spine_check=1 both run from the same state and what they
   write is compared (spine_check.h) */
#include "hos.h"
#include "os.h"
#include "patches.h"
#include <string.h>
#include "image_symbols.h"
#include "spine_check.h"
#include "../../../hrhost/hr_host.h"

const hr_host_api *frame_spine(void);   /* frame_spine.c */

/* (a line at the first call and at each 10,000th) */
static void count_call(volatile int32_t *n, const char *what) {
    const int32_t k = os_atomic_inc(n);
    if (k % 10000 == 1) hos_log("frame spine: %s: %d calls by libs", what, k);
}

/* a block's member 0 in its current copy (agl::UniformBlock: +0x10 the layout, its members' offset +4; +0x18 the copy) */
static uint64_t member_0(uint64_t block) { return G64(block + 0x18) + G32(G64(G64(block + 0x10)) + 4); }

/* (the frames the GPU wrote into the two slots' data) */
static uint64_t grid_stamps(uint64_t buffer) {
    return (uint64_t)G32(member_0(buffer + 0x2bb0) + 0x1540) << 32 | G32(member_0(buffer + 0x2bb0 + 0x90) + 0x1540);
}
/* ---- the depth grid (agl::DepthBufferEx): the flags, the grid's camera and its samples */
PATCH_FUNC(0x80365f00, word(0xd503237f), body(0x7f2d99cdf2bfd4bf), aapcs, none, spine_depth_grid_read, orig, as(x0, buffer)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, buffer);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "report_reader_a");
    const int checked = spine_check_state_begin();
    uint64_t stamps = 0;
    if (checked) {
        stamps = grid_stamps(buffer);
        spine_check_state_add("flags", buffer + 0x8, 0x14);
        spine_check_state_add("grid's camera", buffer + 0x2ce0, 0x240);
        spine_check_state_add("samples", G64(buffer + 0x2cd8), G32(buffer + 0x2cd0) * 8);
        guest_orig(orig, buffer);
        spine_check_state_libs();
    }
    api->spine_depth_read_grid(GP(buffer));
    /* (a frame the GPU finished between the two: libs may read a later one than the game did) */
    if (checked) spine_check_state_end(grid_stamps(buffer) == stamps ? "depth grid's read" : "depth grid's read, the GPU wrote meanwhile");
}

/* ---- the local lights' visibility (gsys::LocalShadowManager): each light's mean, and the sum the GPU counted, set to 0 */
PATCH_FUNC(0x80354060, word(0x39703008), body(0x716da3baefb584c3), aapcs, none, spine_light_visibility_read, orig, as(x0, manager)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, manager);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "render_light_visibility_readback");
    const int checked = spine_check_state_begin();
    if (checked) {
        /* (without visibility both do nothing, and the list may be an old one's) */
        const uint32_t count = G32(manager + 0xc0c) >> 1 & 1 ? 0 : G32(manager + 0xaa8);
        for (uint32_t i = 0; i < count; i++) {
            const uint64_t light = G64(G64(G64(manager + 0xab0) + 8 * (uint64_t)i) + 0x10);
            if (!light) continue;
            spine_check_state_add("a light's visibility", light + 0x7ec, 4);
            if (G32(light + 0x5f8) >> 14 & 1) spine_check_state_add("a light's sum", member_0(light + 0x720), 0x10);
        }
        guest_orig(orig, manager);
        spine_check_state_libs();
    }
    api->spine_light_visibility_read(GP(manager));
    if (checked) spine_check_state_end("light visibility's read");
}

/* ---- the exposure's light sums (gsys::SceneShadingAnalyzer): the averages, the sums set to 0, the tint's and the light's blocks */
PATCH_FUNC(0x80357060, word(0xd503237f), body(0x913d2f9eccdb34d6), aapcs, none, spine_exposure_read, orig, as(x0, analyzer), as(x1, flags)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, analyzer, flags);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "exposure_light_readback");
    const int checked = spine_check_state_begin();
    if (checked) {
        spine_check_state_add("the analyzer", analyzer + 0x2f8, 0x3c0 - 0x2f8);
        spine_check_state_add("the light's block", analyzer + 0x150, 0x88);
        for (uint64_t average = 0x318; average <= 0x358; average += 0x20)
            spine_check_state_add("an average's values", G64(analyzer + average + 8), 4 * G32(analyzer + average));
        spine_check_state_add("sums A", member_0(analyzer + 0x30), 0x10);
        spine_check_state_add("sums B", member_0(analyzer + 0x1d8), 0x10);
        spine_check_state_add("sums C", member_0(analyzer + 0x268), 0x10);
        spine_check_state_add("the tint", member_0(analyzer + 0xc0), 0x90);
        /* (the light's two copies: a uniform block's, each a multiple of 0x100) */
        const uint64_t copy = *(const uint8_t *)GP(analyzer + 0x19a) >> 4, size = (G32(analyzer + 0x190) + 0xffu & ~0xffu) * (uint64_t)*(const uint16_t *)GP(analyzer + 0x198);
        const uint64_t light = member_0(analyzer + 0x150) - copy * size;
        spine_check_state_add("the light, copy 0", light, 0x40);
        spine_check_state_add("the light, copy 1", light + size, 0x40);
        guest_orig(orig, analyzer, flags);
        spine_check_state_libs();
    }
    api->spine_exposure_read(GP(analyzer), (uint32_t)flags, GP(g_scene_owner));
    if (checked) spine_check_state_end("exposure's read");
}

/* ---- the grass and the trees at the frame's start (gsys::FoliageScene): the counters, what the GPU cut and gathered, the
   next cut. What game logic reads is in it: the cuts' messages, the units' cut flags, the gathered things and plants */
/* (gsys::StorageBlockList: +0xc the copies, +0x10 the current one, +0x20 the blocks: the one that will be current) */
static uint64_t next_block(uint64_t list) {
    const uint32_t cur = G32(list + 0x10), next = G32(list + 0xc) > 1 ? 1 - cur : cur;
    return G64(list + 0x20) + 0x90 * (uint64_t)(next < G32(list + 0x18) ? next : 0);
}
static uint32_t at_most(uint32_t a, uint32_t b) { return a < b ? a : b; }
static void add_block_start(const char *name, uint64_t list, uint32_t size) {
    const uint64_t block = next_block(list);
    spine_check_state_add(name, G64(block + 0x18), at_most(G32(block + 0x40), size));
}
/* (a message pool: its ring's slots, its messages) */
static void add_messages(const char *name, uint64_t pool, uint32_t size) {
    spine_check_state_add(name, G64(pool + 8), 16 * G32(pool));
    spine_check_state_add(name, G64(pool + 0x28), size * G32(pool));
}
/* (a record pool: its index of the records in use, and the records, used and free) */
static void add_records(const char *name, uint64_t pool, uint32_t size) {
    const uint32_t count = G32(pool), capacity = G32(pool + 4);
    uint64_t low = ~0ull, high = 0;
    for (uint32_t i = 0; i < count && i < capacity; i++) {
        const uint64_t r = G64(G64(pool + 8) + 8 * (uint64_t)i);
        if (r && r < low) low = r;
        if (r > high) high = r;
    }
    uint32_t k = 0;
    for (uint64_t r = G64(pool + 0x10); r && k < capacity; r = G64(r), k++) {
        if (r < low) low = r;
        if (r > high) high = r;
    }
    spine_check_state_add(name, G64(pool + 8), 8 * capacity);
    if (high) spine_check_state_add(name, low, (uint32_t)(high - low) + size);
}
PATCH_FUNC(0x80586fd0, word(0xd503237f), body(0xd2058f409532ef90), aapcs, none, spine_foliage_scene_begin, orig, as(x0, scene)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, scene);
        return;
    }
    static volatile int32_t n, cuts;
    count_call(&n, "cull_object_b_frame");
    const uint64_t system = G64(*(const uint64_t *)IMG_PTR(0x84c9f2c8)), random = G64(*(const uint64_t *)IMG_PTR(0x84c9df08));
    const uint64_t receiver = G64(scene + 0x18), cut_block = next_block(scene + 0x58);
    const uint32_t cut_count = G32(G64(cut_block + 0x18) + G32(G64(G64(cut_block + 0x10)) + 4 * 12 + 4));
    const int checked = spine_check_state_begin();
    if (checked) {
        spine_check_state_add("the scene", scene, 0x3f8);
        spine_check_state_add("the scene's units and lists", scene + 0x598, 0xf98 - 0x598);
        /* (other threads draw too: only when plants are taken by chance, as more than 128 were cut) */
        const uint64_t gathered = next_block(scene + 0x80 + 8);
        if (G32(G64(gathered + 0x18) + G32(G64(G64(gathered + 0x10)) + 12 + 4)) > 128) spine_check_state_add("the random numbers", random, 0x10);
        if (receiver) {
            spine_check_state_add("the receiver's ring", receiver + 0x80, 0x38);
            spine_check_state_add("the receiver's cut plants", receiver + 0x1b8, 1);
            add_messages("a cut's message", receiver + 0x80, 0x20);
        }
        add_messages("a cut asked for", scene + 0x20, 0x3c);
        add_block_start("the cut block", scene + 0x58, 0x1100);
        for (int kind = 0; kind < 2; kind++) {
            const uint64_t tasks = scene + 0x3f8 + 0x98 * (uint64_t)kind, unit = scene + 0x598 + 0x48 * (uint64_t)kind;
            for (uint32_t i = 0; i < G32(tasks + 0x70); i++) spine_check_state_add("a unit's flags", G64(G64(tasks + 0x78) + 8 * (uint64_t)i) + 0xc, 4);
            if ((G32(scene + 8) & 1) && !G32(unit + 0x10) && G64(unit + 0x40)) {
                const uint32_t next = 1 - G32(unit + 0x1c);
                const uint64_t list = G64(unit + 0x40) + 0x28 * (uint64_t)(next < G32(unit + 0x38) ? next : 0);
                const uint32_t cur = G32(list + 0x10);
                const uint64_t block = G64(list + 0x20) + 0x90 * (uint64_t)(cur < G32(list + 0x18) ? cur : 0);
                spine_check_state_add("the units' block", G64(block + 0x18), at_most(G32(block + 0x40), 0x10100));
            }
        }
        static const uint16_t counters[] = {0x6b8, 0x6f8, 0x968, 0xa98, 0xbc8, 0xcf8, 0xe28, 0xf58};
        for (int i = 0; i < 8; i++) add_block_start("a list's counters", scene + counters[i] + 0x18, 0x60);
        for (int i = 0; i < 3; i++) {
            const uint64_t gather = scene + 0x80 + 0x128 * (uint64_t)i;
            const uint64_t block = next_block(gather + 8);
            for (int m = 0; m < 12; m++) spine_check_state_add("the gathered things' counts", G64(block + 0x18) + G32(G64(G64(block + 0x10)) + 12 * (uint64_t)m + 4), 4);
            for (int b = 0; b < 2; b++) {
                add_records("a gathered thing", gather + 0x68 + 0x20 * (uint64_t)b, 0x4c);
                add_records("a gathered point", gather + 0xe8 + 0x20 * (uint64_t)b, 0x28);
            }
            spine_check_state_add("the things' keys", G64(gather + 0xa8), 8 * G32(gather + 0xb4));
            const uint32_t plants = G32(gather + 0xb8) < 2 ? G32(gather + 0xb8) : 0;
            spine_check_state_add("the cut plants", G64(gather + 0xc8 + 0x10 * (uint64_t)plants + 8), 0x44 * G32(gather + 0xc8 + 0x10 * (uint64_t)plants));
        }
        guest_orig(orig, scene);
        spine_check_state_libs();
    }
    api->spine_foliage_scene_begin(GP(scene), GP(system), GP(random));
    if (checked) spine_check_state_end("foliage's frame start");
    if (cut_count && os_atomic_inc(&cuts) <= 20) hos_log("frame spine: the grass cut record: %u cuts read back", cut_count);
}

/* ---- a visibility query of game logic (agl::VisibilityQuery): the three slots, the result */
PATCH_FUNC(0x80825460, word(0xd503237f), body(0x64eaf40405afb767), aapcs, none, spine_visibility_read, orig, as(x0, query)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, query);
        return;
    }
    static volatile int32_t n, results;
    count_call(&n, "occl_query_result_read");
    const int checked = spine_check_state_begin();
    if (checked) {
        spine_check_state_add("the query", query, 0x28);
        guest_orig(orig, query);
        spine_check_state_libs();
    }
    api->spine_visibility_read(GP(query));
    if (checked) spine_check_state_end("visibility query's read");
    if ((*(const uint8_t *)GP(query + 0x20) & 1) && os_atomic_inc(&results) <= 5) hos_log("frame spine: a visibility query's result: %llu samples", (unsigned long long)G64(query + 0x18));
}

/* ---- the depth analysis (agl::DepthBufferEx): the cells', the picture's and the ranges' depths */
PATCH_FUNC(0x80652a80, word(0x79402008), body(0xb31c578f5ac4fad1), aapcs, none, spine_depth_work_read, orig, as(x0, buffer), as(x1, view)) {
    const hr_host_api *api = frame_spine();
    if (!api) {
        guest_orig(orig, buffer, view);
        return;
    }
    static volatile int32_t n, on;
    count_call(&n, "depth_grid_result_read");
    if ((G32(buffer + 8) >> 7 & 1) && os_atomic_inc(&on) == 1) hos_log("frame spine: the depth analysis is on");
    const int checked = spine_check_state_begin();
    const uint64_t work = member_0(buffer + 0x2b20);
    uint32_t stamp = 0;
    if (checked) {
        stamp = G32(work + 0x58e4);
        spine_check_state_add("flags", buffer + 0x8, 0x14);
        spine_check_state_add("the depths", buffer + 0x2f20, 0x30);
        spine_check_state_add("the cells", G64(buffer + 0x2f28), 12 * G32(buffer + 0x2f20));
        guest_orig(orig, buffer, view);
        spine_check_state_libs();
    }
    api->spine_depth_work_read(GP(buffer), (uint32_t)view);
    if (checked) spine_check_state_end(G32(work + 0x58e4) == stamp ? "depth analysis' read" : "depth analysis' read, the GPU wrote meanwhile");
}
