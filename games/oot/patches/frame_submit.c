/* Game patch: what the CPU submits to the NVN queues (docs/graphics/seam/nvn-ownership.md, section A): with hr.spine,
   libs' functions (libs/src/agl/agl_GpuJobs.cpp) instead of the game's. Off: the game's own functions */
#include "hos.h"
#include "os.h"
#include "patches.h"
#include "image_symbols.h"
#include "spine_check.h"
#include <string.h>
#include "../../../hrhost/hr_host.h"

extern volatile int64_t hos_present_count;
const hr_host_api *frame_spine_any(void);   /* frame_spine.c */

/* (a line at the first call and at each 10,000th) */
static void count_call(volatile int32_t *n, const char *what) {
    const int32_t k = os_atomic_inc(n);
    if (k % 10000 == 1) hos_log("frame spine: %s: %d calls by libs", what, k);
}

/* (each 300 presents: how often each way of submitting ran so far) */
static void log_counts(const hr_host_api *api) {
    static volatile int32_t logged;
    const int32_t now = (int32_t)(hos_present_count / 300);
    if (os_atomic_xchg(&logged, now) == now) return;
    uint32_t c[12];
    api->spine_submit_counts(c);
    hos_log("frame spine: submits so far: at once %u, fenced %u, fence waits %u, put on the waiting list %u, sorted submits %u (%u lists, %u at most, %u without the lock), layer lists %u, holder %u, flushes %u, finishes %u",
            c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7], c[8], c[9], c[10], c[11]);
}

/* ---- a list ends: it waits for the frame's submit or is submitted now */
PATCH_FUNC(0x8007de00, word(0xd503237f), body(0x581d81c23e293b9a), aapcs, none, submit_end_list, orig, as(x0, jobs), as(x1, holder), as(w2, kind), as(w3, list), as(w4, now)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) {
        guest_orig(orig, jobs, holder, kind, list, now);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "job_gpu_sync");
    api->spine_submit_end_list(GP(jobs), GP(holder), kind, (int32_t)list, now);
}
PATCH_FUNC(0x806668b0, word(0xd503237f), body(0xa327128f2da66741), aapcs, none, submit_end_compute_list, orig, as(x0, holder)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) {
        guest_orig(orig, holder);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "frame_list_end_submit");
    log_counts(api);
    const int alternate = spine_alternate_begin_for("frame_list_end_submit", *(uint8_t *)GP(holder + 0x182) + 0x100u * (G64(holder + 0x178) != 0));
    if (alternate == 1)
        guest_orig(orig, holder);
    else
        api->spine_submit_end_compute_list(GP(holder));
    if (alternate) spine_alternate_end();
}

/* ---- submits */
PATCH_FUNC(0x834c0540, word(0xd503237f), body(0x9d29e8ed8ec8a25d), aapcs, none, submit_holder, orig, as(x0, jobs), as(x1, holder), as(w2, flushes), as(w3, finishes)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) {
        guest_orig(orig, jobs, holder, flushes, finishes);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "holder_submit");
    const int alternate = spine_alternate_begin("holder_submit");
    if (alternate == 1)
        guest_orig(orig, jobs, holder, flushes, finishes);
    else
        api->spine_submit_holder(GP(jobs), GP(holder), flushes, finishes);
    if (alternate) spine_alternate_end();
}
PATCH_FUNC(0x83539880, word(0x34000862), body(0xd50d0adde48d1525), aapcs, none, submit_lists, orig, as(w0, kind), as(x1, lists), as(w2, count), as(w3, flushes), as(w4, finishes)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) {
        guest_orig(orig, kind, lists, count, flushes, finishes);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "layer_lists_submit");
    api->spine_submit_lists(kind, GP(lists), (int32_t)count, flushes, finishes);
}
/* With hr.spine_check=1: the order of the lists. The game's function first sorts copies of the lists, which have no
   commands, so it submits nothing. Then ours sorts and submits the real ones */
enum { KINDS = 6, LIST_SIZE = 0x98, MOST_LISTS = 256 };
#define ARG_OF(p) (uint64_t)(uintptr_t)(p)
static struct {
    uint8_t jobs[0x490];
    uint8_t lists[KINDS][MOST_LISTS][LIST_SIZE];
    uint64_t order[KINDS][MOST_LISTS];
    uint64_t real[KINDS][MOST_LISTS];
    uint32_t count[KINDS];
} s_copy __attribute__((aligned(16)));
static uint64_t waiting_of(uint64_t jobs, int kind) { return jobs + 8 + (uint64_t)kind * 0x60 + 0x10 + *(uint8_t *)GP(jobs + 0x281) * 0x10u; }
static int copy_jobs(uint64_t jobs) {
    memcpy(s_copy.jobs, GP(jobs), sizeof s_copy.jobs);
    memset(s_copy.jobs + 0x288, 0, 0x20);   /* (the lock: the copy's is free) */
    for (int k = 0; k < KINDS; k++) {
        const uint64_t w = waiting_of(jobs, k);
        const uint32_t n = G32(w);
        if (n > MOST_LISTS) return 0;
        s_copy.count[k] = n;
        for (uint32_t i = 0; i < n; i++) {
            s_copy.real[k][i] = ((uint64_t *)GP(G64(w + 8)))[i];
            memcpy(s_copy.lists[k][i], GP(s_copy.real[k][i]), LIST_SIZE);
            s_copy.lists[k][i][0x58] &= (uint8_t)~1u;   /* (no commands) */
            s_copy.order[k][i] = ARG_OF(s_copy.lists[k][i]);
        }
        const uint64_t order = ARG_OF(s_copy.order[k]);
        memcpy(s_copy.jobs + (w - jobs) + 8, &order, 8);
    }
    return 1;
}
static void compare_order(uint64_t jobs) {
    static int32_t compared, differ, lists, moved, equal_keys;
    int bad = 0;
    for (int k = 0; k < KINDS; k++) {
        const uint64_t *ours = (const uint64_t *)GP(G64(waiting_of(jobs, k) + 8));
        for (uint32_t i = 0; i < s_copy.count[k]; i++) {
            const uint32_t from = (uint32_t)((s_copy.order[k][i] - ARG_OF(s_copy.lists[k])) / LIST_SIZE);
            lists++;
            moved += from != i;
            if (i && G32(ours[i] + 0x68) == G32(ours[i - 1] + 0x68)) equal_keys++;
            if (s_copy.real[k][from] == ours[i]) continue;
            if (!bad && differ < 5) hos_log("spine check: submit order: kind %d, place %u: the game's list is another than libs'", k, i);
            bad = 1;
        }
    }
    differ += bad;
    if (++compared % 100 == 0)
        hos_log("spine check: submit order: %d compared, %d differ; %d lists, %d of them moved by the sort, %d with the key of the one before", compared, differ, lists, moved, equal_keys);
}
PATCH_FUNC(0x80527f00, word(0xd503237f), body(0xdad31c46b719de37), aapcs, none, submit_waiting, orig, as(x0, jobs)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) {
        guest_orig(orig, jobs);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "frame_submit_queues");
    const int checked = spine_check_control() == 1 && copy_jobs(jobs);
    if (checked) guest_orig(orig, ARG_OF(s_copy.jobs));
    api->spine_submit_waiting(GP(jobs));
    if (checked) compare_order(jobs);
}

/* ---- primary gate, single list submit, events, window & present (sections A & B) */
PATCH_FUNC(0x835397a0, word(0xd503237f), body(0xbf795632a87b7111), aapcs, none, submit_list, orig, as(x0, list), as(w1, kind), as(w2, flushes), as(w3, finishes)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) {
        guest_orig(orig, list, kind, flushes, finishes);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "layer_list_submit");
    api->spine_submit_list(kind, GP(list), flushes, finishes);
}
PATCH_FUNC(0x802eb390, word(0xd503237f), body(0xa634da3b9cd8f2c8), aapcs, none, primary_gate, orig, as(x0, primary)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) {
        guest_orig(orig, primary);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "frame_gate_primary");
    api->spine_primary_gate();
}
PATCH_FUNC(0x83490800, word(0xd000c0e9), body(0x862aa1fa8fac3b41), aapcs, none, primary_signal, orig, as(x0, primary)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) {
        guest_orig(orig, primary);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "primary_signal");
    api->spine_primary_signal();
}
PATCH_FUNC(0x80547f20, word(0xd503237f), body(0xdc557469472b28b1), aapcs, none, frame_present_a, orig, as(x0, frame)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) {
        guest_orig(orig, frame);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "frame_queue_present");
    api->spine_frame_present(GP(frame));
}
PATCH_FUNC(0x8348c9b0, word(0xd503237f), body(0x3026d3d98104ef1b), aapcs, none, frame_present_b, orig, as(x0, frame)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) {
        guest_orig(orig, frame);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "frame_queue_present_b");
    api->spine_frame_present(GP(frame));
}
PATCH_FUNC(0x8348cb20, word(0xd503237f), body(0x33cb035e947b90ba), aapcs, none, frame_timestamps_a, orig, as(x0, frame)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) {
        guest_orig(orig, frame);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "frame_timestamps_a");
    api->spine_frame_timestamps(GP(frame));
}
PATCH_FUNC(0x83b6eb50, word(0xd503237f), body(0x9b9e2b9c7a7e66c3), aapcs, none, frame_timestamps_b, orig, as(x0, frame)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) {
        guest_orig(orig, frame);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "frame_timestamps_b");
    api->spine_frame_timestamps(GP(frame));
}
PATCH_FUNC(0x80547fc0, word(0x39432008), body(0x2d495dfdc779d1cb), aapcs, none, window_recreate, orig, as(x0, window)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) {
        guest_orig(orig, window);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "window_recreate");
    api->spine_window_recreate(GP(window));
}
PATCH_FUNC(0x80f69970, word(0x3942a008), body(0x1b7e99ae859cda46), aapcs, none, window_interval, orig, as(x0, window), as(w1, interval)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) {
        guest_orig(orig, window, interval);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "window_interval");
    api->spine_window_interval(GP(window), interval);
}
PATCH_FUNC(0x81207c80, word(0x3902a401), body(0x335ff8fd231ab029), aapcs, none, window_active_textures, orig, as(x0, window), as(w1, count)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) {
        guest_orig(orig, window, count);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "window_active_textures");
    api->spine_window_active_textures(GP(window), count);
}
PATCH_FUNC(0x834bbd40, word(0xd503237f), body(0xdf2959400ec320dc), aapcs, none, list_event_signal, orig, as(x0, event), as(x1, holder)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) {
        guest_orig(orig, event, holder);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "list_event_signal");
    api->spine_event_signal(GP(event), GP(holder));
}
PATCH_FUNC(0x834bbe40, word(0xd503237f), body(0xb729cf6a9f2fc02c), aapcs, none, list_event_wait, orig, as(x0, event), as(x1, holder)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) {
        guest_orig(orig, event, holder);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "list_event_wait");
    api->spine_event_wait(GP(event), GP(holder));
}
PATCH_FUNC(0x80527e90, word(0xd503237f), body(0x0e4a7af55da7c70e), aapcs, none, submit_waiting_and_handle, orig, as(x0, queue), as(x1, handle)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) {
        guest_orig(orig, queue, handle);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "submit_waiting_and_handle");
    api->spine_submit_waiting_and_handle(GP(queue), (const uint64_t *)GP(handle));
}
PATCH_FUNC(0x834bf260, word(0xd503237f), body(0x6fba1a13f4bd8b36), aapcs, none, conservative_raster, orig, as(x0, manager), as(x1, holder), as(w2, mode), as(w3, bits)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) {
        guest_orig(orig, manager, holder, mode, bits);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "conservative_raster");
    api->spine_conservative_raster(GP(manager), GP(holder), mode, bits);
}
PATCH_FUNC(0x834bb770, word(0xd503237f), body(0x7fb65a823e0fb1c0), aapcs, none, cull_pass_mark, orig, as(x0, holder), as(w1, mode)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) {
        guest_orig(orig, holder, mode);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "cull_pass_mark");
    api->spine_set_recording_mode(GP(holder), mode);
}
PATCH_FUNC(0x8028c690, word(0xd503237f), body(0x8761e501f83aa874), aapcs, none, wait_view_depth, orig, as(x0, config), as(x1, holder), as(w2, view_index)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) {
        guest_orig(orig, config, holder, view_index);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "wait_view_depth");
    api->spine_wait_view_depth(GP(config), GP(holder), view_index);
}
PATCH_FUNC(0x80c4df80, word(0xd503237f), body(0x15b065550fb7c5af), aapcs, w0, list_end_commands, orig, as(x0, list)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) return (uint32_t)guest_orig(orig, list);
    static volatile int32_t n;
    count_call(&n, "list_end_commands");
    return api->spine_list_end_commands(GP(list));
}
PATCH_FUNC(0x8007da20, word(0xd503237f), body(0x62a9537a55cf03ae), aapcs, x0, list_end_b, orig, as(x0, recorder), as(x1, holder), as(w2, index)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) return guest_orig(orig, recorder, holder, index);
    static volatile int32_t n;
    count_call(&n, "layer_list_end_b");
    const uint64_t r = (uint64_t)(uintptr_t)api->spine_list_end(GP(recorder), GP(holder), (int32_t)index);
    return r;
}
PATCH_FUNC(0x805902c0, word(0xd503237f), body(0xf87c817032093429), aapcs, none, frame_present_submit, orig, as(x0, frame)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) {
        guest_orig(orig, frame);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "frame_present_submit");
    api->spine_frame_submit_present(GP(frame));
}
PATCH_FUNC(0x8042cd20, word(0xd503237f), body(0xb83b0c7d923ef6a5), aapcs, none, frame_end_wait_gate, orig, as(x0, frame)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) {
        guest_orig(orig, frame);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "frame_end_wait_and_gate");
    api->spine_frame_end_wait_gate(GP(frame));
}
PATCH_FUNC(0x81207a50, word(0xd503237f), body(0x6010b4913195c5b9), aapcs, none, frame_wait_acquire, orig, as(x0, frame)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) {
        guest_orig(orig, frame);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "frame_wait_present_acquire");
    api->spine_frame_wait_acquire(GP(frame));
}
PATCH_FUNC(0x804581b0, word(0xd503237f), body(0x7753b1f301c2332f), aapcs, w0, agl_cmdbuf_begin, orig, as(x0, list), as(x1, label)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) return (uint32_t)guest_orig(orig, list, label);
    static volatile int32_t n;
    count_call(&n, "agl_cmdbuf_begin");
    return api->spine_cmdbuf_begin(GP(list), label ? GP(label) : NULL);
}

PATCH_FUNC(0x80bd2690, word(0xd503237f), body(0x08686a91907715b7), aapcs, none, gfx_immediate_end, orig, as(x0, holder), as(x1, command_used), as(x2, control_used), as(x3, waits)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) {
        guest_orig(orig, holder, command_used, control_used, waits);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "gfx_immediate_end");
    api->spine_immediate_end(GP(holder), command_used ? (uint64_t *)GP(command_used) : NULL,
                             control_used ? (uint64_t *)GP(control_used) : NULL, (uint32_t)waits);
}

PATCH_FUNC(0x802eb020, word(0xd503237f), body(0xa6d89e22c9dc4339), aapcs, none, frame_proc_draw, orig, as(x0, frame)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) {
        guest_orig(orig, frame);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "frame_proc_draw");
    api->spine_frame_proc_draw(GP(frame));
}

PATCH_FUNC(0x834c0660, word(0xd503237f), body(0x8f7b818cdc07f8af), aapcs, w0, jobs_begin_list, orig, as(x0, jobs), as(x1, holder), as(w2, kind), as(w3, sort_key)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) return (int32_t)guest_orig(orig, jobs, holder, kind, sort_key);
    static volatile int32_t n;
    count_call(&n, "jobs_begin_list");
    return api->spine_jobs_begin_list(GP(jobs), GP(holder), (uint32_t)kind, (int32_t)sort_key);
}

PATCH_FUNC(0x80665980, word(0xd503237f), body(0xc204a08a334808fc), aapcs, none, frame_head_begin, orig, as(x0, jobs), as(x1, holder)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) {
        guest_orig(orig, jobs, holder);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "frame_head_begin");
    api->spine_jobs_begin_head(GP(jobs), holder ? GP(holder) : NULL);
}
