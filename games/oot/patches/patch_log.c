/* The direct back end's game patches (games/oot/patches/passes.c, job_sync.c, rt_ids.c,
   depth_copy.c, cull_lists.c, mesh_binds.c, mesh_system.c, sky_lut.c): one log line each every 600 presents with debug.logpatch, called from the present in direct mode only. */
#include "patches.h"

void passes_log(double frames);
void job_sync_log(double frames);
void rt_ids_log(double frames);
void depth_copy_log(double frames);
void cull_lists_log(double frames);
void mesh_binds_log(double frames);
void mesh_system_log(double frames);
void sky_lut_log(double frames);
void cull_lists_ab_log(double frames);
void depth_grid_log(double frames);
void gpu_readers_log(double frames);
void vfx_particles_log(double frames);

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

void patches_frame(void) {
    diag_trace_frame();   /* (diag_trace.c: debug.trace's sites checked; debug.modelwalk at the dump's present) */
    diag_walk_frame();
    static long long presents;
    if (++presents % 600) return;
    /* (the A/B switches since the shared memory model, each when on: debug.cullgpureset, debug.depthgridgpu,
       debug.gpureaders, debug.vfxgpu) */
    cull_lists_ab_log(600);
    depth_grid_log(600);
    gpu_readers_log(600);
    vfx_particles_log(600);
    static int on = -1;
    if (on < 0) on = hos_log_switch(SET_DBG_LOGPATCH);
    if (!on) return;
    textures_log(600);
    passes_log(600);
    job_sync_log(600);
    rt_ids_log(600);
    depth_copy_log(600);
    cull_lists_log(600);
    mesh_binds_log(600);
    mesh_system_log(600);
    void hos_oot_hud_log(void);   /* (oot_probes.c) */
    hos_oot_hud_log();
    sky_lut_log(600);
}
