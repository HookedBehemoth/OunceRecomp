/* The direct back end's game patches (games/oot/patches/passes.c, job_sync.c,
   depth_copy.c, cull_lists.c, mesh_binds.c, sky_lut.c): one log line each every 600 presents with debug.logpatch, called from the present in direct mode only. */
#include "patches.h"
#include "../../../hrhost/hr_host.h"

void passes_log(double frames);
void job_sync_log(double frames);
void depth_copy_log(double frames);
void cull_lists_log(double frames);
void mesh_binds_log(double frames);
void sky_lut_log(double frames);

void diag_trace_frame(void);
void diag_walk_frame(void);

/* the textures and descriptors the game makes, whatever makes them */
extern volatile int64_t nvn_texture_inits, nvn_texture_inits_dta, nvn_texture_registrations;
static void textures_log(double frames) {
    static int64_t last[3];
    const int64_t now[3] = {nvn_texture_inits, nvn_texture_inits_dta, nvn_texture_registrations};
    hos_log("direct textures: a frame: %.2f initialized (%.2f by the dynamic texture allocator), %.2f ids registered",
            (now[0] - last[0]) / frames, (now[1] - last[1]) / frames, (now[2] - last[2]) / frames);
    for (int i = 0; i < 3; i++) last[i] = now[i];
}

/* how often each way of submitting ran so far (libs' agl::g_SubmitCounts: agl_GpuJobs.cpp) */
static void submits_log(void) {
    uint32_t c[12];
    hr_host_spine_submit_counts(c);
    hos_log("frame spine: submits so far: at once %u, fenced %u, fence waits %u, put on the waiting list %u, sorted submits %u (%u lists, %u at most, %u without the lock), layer lists %u, holder %u, flushes %u, finishes %u",
            c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7], c[8], c[9], c[10], c[11]);
}

void patches_frame(void) {
    diag_trace_frame();   /* (diag_trace.c: debug.trace's sites checked; debug.modelwalk at the dump's present) */
    diag_walk_frame();
    static long long presents;
    if (++presents % 600) return;
    static int on = -1;
    if (on < 0) on = hos_log_switch(SET_DBG_LOGPATCH);
    if (!on) return;
    textures_log(600);
    submits_log();
    passes_log(600);
    job_sync_log(600);
    depth_copy_log(600);
    cull_lists_log(600);
    mesh_binds_log(600);
    void hos_oot_hud_log(void);   /* (oot_probes.c) */
    hos_oot_hud_log();
    sky_lut_log(600);
}
