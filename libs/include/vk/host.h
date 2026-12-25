/* What the renderer calls in the game executable besides os.h's functions: the host's functions, declared here and
   defined in runtime/ and libs/, and rx_nvn.h's services of the API layer (nvn_gpu_read, nvn_gpu_write,
   nvn_gpu_address_limit, nvn_fmt_bpb, nvn_depth_minus_w) and settings.h's setting_*. The renderer is linked statically
   into the executable, so these are plain calls. */
#ifndef OUNCE_RENDERER_HOST_H
#define OUNCE_RENDERER_HOST_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* the log (libs/src/ounce/ounce_Log.cpp): a line; the lines queued so far written out now, before the back end ends
   the process itself (replay_fatal), so a device lost's report is not lost with it */
void hos_log_line(const char *line);
void hos_log_flush(void);
/* the run ends with the message and a crash report (libs/src/ounce/ounce_Log.cpp); c the guest's registers, or NULL */
struct GuestContext;
void hos_fatal(struct GuestContext *c, const char *fmt, ...);
/* clocks (libs/src/guest/guest_Clock.cpp): the guest tick (31.25 MHz from the start), host ns */
uint64_t hos_ticks(void);
int64_t hos_now_ns(void);
/* [p, p + n) is mapped host memory (libs/src/guest/guest_Memory.cpp) */
int hos_mapped_range(const void *p, size_t n);
/* (libs/src/guest/guest_Memory.cpp) the host ranges the guest's memory is mapped at, as base and size pairs: the static image, the
   heap, the address space regions, the system region (debug.dlist's frame header: an address in a uniform block is
   compared by its offset there, which does not change from run to run) */
void hos_memory_regions(uint64_t out[8]);
/* (runtime/nvn_native.c) the guest's call of nvnTextureInitialize on this thread, for the texture the back end is told of
   now: its return address and its caller's (0 for a texture told of later) */
void nvn_texture_site(uint64_t out[2]);
/* (runtime/nvn_native.c, debug.drawlog) the guest's frame chain on this thread now: x30, then the return addresses up
   the x29 chain, at most n; the count written (0: no guest context) */
int nvn_guest_frames(uint64_t *out, int n);
/* debug.dlist's issuers (libs/src/guest/guest_Call.cpp): nonzero while the capture wants them (the generated patch entries
   then push their labels); this thread's: the labels innermost first
   (at most cap), the guest's frames (at most *nframes, set to the count); the count of labels */
extern volatile int32_t hos_issuer_armed;
int hos_issuer_get(const char **labels, int cap, uint64_t *frames, int *nframes);
/* (runtime/scenario.c) the first present the player was in play at, -1 not yet: debug.dlist's @k counts from it in a run
   whose shots do not count from a scenario's anchor */
long long hos_first_in_play(void);
/* the window (libs/src/host/media/host_Window.cpp), for renderer_start(1): its Vulkan surface made (SDL_Vulkan_CreateSurface: X11
   or Wayland; instance a VkInstance, surface_out a VkSurfaceKHR *), 1 if made; its size in pixels */
int hos_window_vulkan_surface(void *instance, void *surface_out);
void hos_window_pixel_size(int *width, int *height);

/* The guest's memory and the host's ledger (libs/src/ounce/ounce_MemoryReport.cpp): resident bytes by mincore, so the main memory
   line can split the process's anonymous pages into the guest's and the host's */
typedef struct hos_mem_figures {
    uint64_t ours;          /* the host ledger's sum (hos_ledger.h) */
    uint64_t handed_out;    /* address space handed to the guest: program, system region, heap, address regions */
    uint64_t pages;         /* pages AllocateMemoryPages / MapPhysicalMemory mapped (address regions, VAMM region) */
    uint64_t used_told;     /* the used memory the game is told (QueryMemoryInfo, svc GetInfo 7) */
    uint64_t total_told;    /* the total it is told */
    uint64_t res_program, res_system, res_heap, res_regions, res_vamm;   /* resident */
} hos_mem_figures;
/* The ledger's owners in MB into out, and the figures of the guest's memory */
size_t hos_mem_ledger(char *out, size_t cap, hos_mem_figures *f);

#ifdef __cplusplus
}
#endif
#endif
