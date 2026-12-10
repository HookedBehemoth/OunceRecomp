/* Direct host command-handle table (runtime/nvn_handles.c): maps 64-bit NVNcommandHandle values directly to the
   renderer's List* without allocating per-recording byte buffers or writing COPY_MARK sentinels into guest memory.
   - Handles are (generation << 32) | slot_id in never-freed chunks for lock-free lookups.
   - Handles with a control-memory position are indexed in 64 KiB buckets and retired immediately when
     nvnCommandBufferAddControlMemory recycles that control-memory range (or when nvnDeviceFinalizeCommandHandle
     finalizes a handle). The renderer's atomic List reference count keeps in-flight submissions and callers alive. */
#ifndef OUNCE_NVN_HANDLES_H
#define OUNCE_NVN_HANDLES_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint64_t made;
    uint64_t live;
    uint64_t released;
    uint64_t calls;
} nvn_handle_stats;

typedef void (*nvn_handle_release_fn)(void *list);

/* (the table's fatal errors, more handles live than it holds or no memory, end the run: runtime/hos.h's) */
struct GuestContext;
void hos_fatal(struct GuestContext *c, const char *fmt, ...);
uint64_t nvn_handle_publish(void *list, uint64_t hw_bytes, uint64_t ctl);
void *nvn_handle_lookup(uint64_t handle, uint64_t *hw_bytes);
void nvn_handle_release_range(uint64_t lo, uint64_t hi, nvn_handle_release_fn on_release);
void nvn_handle_finalize(uint64_t handle, nvn_handle_release_fn on_release);
void nvn_handle_note_calls(uint64_t n);
void nvn_handle_get_stats(nvn_handle_stats *out);

#ifdef __cplusplus
}
#endif
#endif
